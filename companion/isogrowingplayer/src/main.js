import { InstanceBase, InstanceStatus, Regex } from '@companion-module/base'
import { PlayerClient, MAX_FILES, MAX_MARKERS } from './client.js'
import { buildPresets } from './presets.js'

export const UpgradeScripts = []

const choice = (list) => list.map(([id, label]) => ({ id, label }))
const numbers = (count, text) => Array.from({ length: count }, (_, i) => ({ id: String(i + 1), label: `${text} ${i + 1}` }))
const dropdown = (id, label, choices) => ({ id, type: 'dropdown', label, default: choices[0].id, choices })

export const DECKS = choice([
	['player', 'Player'],
	['playlist', 'Playlist player'],
])
export const FILE_STATES = ['GROWING', 'BUFFER', 'NO DATA', 'FINISHED', 'UNREADABLE', 'PROBING', 'NONE']

const PLAYER_TRANSPORT = choice([
	['toggle', 'Play / pause'],
	['play', 'Play'],
	['pause', 'Pause'],
	['live', 'Go to the live end'],
	['start', 'Start of the file'],
	['end', 'End of the file'],
	['frame/back', 'One frame back'],
	['frame/forward', 'One frame forward'],
	['jump/-5', '5 s back'],
	['jump/-1', '1 s back'],
	['jump/1', '1 s forward'],
	['jump/5', '5 s forward'],
])
const PLAYER_SPEEDS = choice([
	['0', '0 % (still)'],
	['25', '25 %'],
	['33', '33 %'],
	['50', '50 %'],
	['100', '100 %'],
	['150', '150 %'],
	['200', '200 %'],
	['down', '-5 %'],
	['up', '+5 %'],
])
const PLAYLIST_SPEEDS = choice([
	['25', '25 %'],
	['50', '50 %'],
	['100', '100 %'],
])
const AB = choice([
	['a', 'Set A'],
	['b', 'Set B'],
	['ab/clear', 'Clear A-B'],
	['ab/play', 'Play A-B'],
	['ab/loop', 'Repeat A-B (toggle)'],
	['ab/add', 'Add A-B to the playlist'],
	['recmarker/previous', 'Previous recorder marker'],
	['recmarker/next', 'Next recorder marker'],
	['recmarker/add', 'Recorder marker to the playlist'],
])
const MARKS = choice([
	['mark/5', 'Last 5 s'],
	['mark/1', 'Last 1 s'],
	['mark/2', 'Last 2 s'],
	['mark/3', 'Last 3 s'],
	['mark/10', 'Last 10 s'],
	['mark/15', 'Last 15 s'],
	['mark/30', 'Last 30 s'],
	['custom/1', 'Custom length C1'],
	['custom/2', 'Custom length C2'],
	['custom/3', 'Custom length C3'],
	['custom/4', 'Custom length C4'],
	['from/toggle', 'Count from playhead / live end (toggle)'],
	['from/playhead', 'Count from the playhead'],
	['from/live', 'Count from the live end'],
])
const PLAYLIST_TRANSPORT = choice([
	['toggle', 'Play / pause'],
	['play', 'Play'],
	['pause', 'Pause'],
	['stop', 'Stop'],
	['previous', 'Previous marker'],
	['next', 'Next marker'],
	['auto', 'Automatic next marker (toggle)'],
	['loop', 'Loop the list (toggle)'],
	['select/previous', 'Select the previous marker'],
	['select/next', 'Select the next marker'],
	['selected/cue', 'Cue the selected marker'],
	['selected/play', 'Play the selected marker'],
	['selected/toplayer', 'Selected marker to the player'],
	['selected/remove', 'Remove the selected marker'],
])
const OUTPUTS = choice([
	['ndi/player/toggle', 'NDI player: toggle'],
	['ndi/player/on', 'NDI player: on'],
	['ndi/player/off', 'NDI player: off'],
	['ndi/playlist/toggle', 'NDI playlist: toggle'],
	['ndi/playlist/on', 'NDI playlist: on'],
	['ndi/playlist/off', 'NDI playlist: off'],
	['monitor/player', 'Listen to the player (toggle)'],
	['monitor/playlist', 'Listen to the playlist player (toggle)'],
	['monitor/off', 'Monitoring off'],
])

export default class IsoGrowingPlayerInstance extends InstanceBase {
	constructor(internal) {
		super(internal)
		this.client = new PlayerClient()
	}

	async init(config) {
		this.config = config
		this.client.on('update', (changed) => this.onUpdate(changed))
		this.client.on('online', (on) => this.onOnline(on))
		this.client.on('error', (e) => this.updateStatus(InstanceStatus.ConnectionFailure, e.message))
		this.setActionDefinitions(this.actions())
		this.setFeedbackDefinitions(this.feedbacks())
		this.setVariableDefinitions(this.variables())
		const { structure, presets } = buildPresets(this.label)
		this.setPresetDefinitions(structure, presets)
		await this.connect()
	}

	async destroy() {
		this.client.removeAllListeners()
		this.client.close()
	}

	async configUpdated(config) {
		this.config = config
		await this.connect()
	}

	async connect() {
		this.updateStatus(InstanceStatus.Connecting)
		try {
			await this.client.open(this.config)
		} catch (e) {
			this.updateStatus(InstanceStatus.ConnectionFailure, e.message)
		}
	}

	getConfigFields() {
		return [
			{
				type: 'static-text',
				id: 'info',
				width: 12,
				label: 'Setup',
				value: 'In ISO GrowingPlayer open Remote control (OSC, MIDI), tick "Listen for OSC commands" and enter the same port here.',
			},
			{ type: 'textinput', id: 'host', label: 'ISO GrowingPlayer address', width: 8, default: '127.0.0.1', regex: Regex.IP },
			{ type: 'number', id: 'port', label: 'OSC port', width: 4, default: 8100, min: 1, max: 65535 },
			{
				type: 'number',
				id: 'localPort',
				label: 'Local UDP port for the status (0 = automatic; set it to open the firewall for it)',
				width: 12,
				default: 0,
				min: 0,
				max: 65535,
			},
		]
	}

	onOnline(on) {
		if (on) this.updateStatus(InstanceStatus.Ok)
		else this.updateStatus(InstanceStatus.ConnectionFailure, 'ISO GrowingPlayer does not answer — is OSC switched on under Remote control?')
		this.setVariableValues({ online: on ? 1 : 0 })
		this.checkAllFeedbacks()
	}

	onUpdate(changed) {
		this.setVariableValues(changed)
		this.checkAllFeedbacks()
	}

	v(id) {
		return this.client.values[id]
	}

	/** An action whose dropdown values are OSC paths below `prefix`. */
	pathAction(name, prefix, choices, description) {
		return {
			name,
			description,
			options: [dropdown('command', 'Command', choices)],
			callback: async ({ options }) => this.client.send(`/isogp/${prefix}${options.command}`),
		}
	}

	actions() {
		const percent = { id: 'percent', type: 'number', label: 'Speed (%)', default: 50, min: 0, max: 200 }
		return {
			player_transport: this.pathAction('Player: transport', 'player/', PLAYER_TRANSPORT),
			player_speed: this.pathAction('Player: speed', 'player/speed/', PLAYER_SPEEDS),
			player_speed_value: {
				name: 'Player: speed (any value)',
				options: [percent],
				callback: async ({ options }) => this.client.send('/isogp/player/speed', Math.round(Number(options.percent))),
			},
			player_ab: this.pathAction('Player: A-B', 'player/', AB),
			player_mark: this.pathAction('Player: mark the last seconds', 'player/', MARKS),
			player_mark_value: {
				name: 'Player: mark the last N seconds (any number)',
				options: [{ id: 'seconds', type: 'number', label: 'Seconds', default: 8, min: 1, max: 3600 }],
				callback: async ({ options }) => this.client.send(`/isogp/player/mark/${Math.round(Number(options.seconds))}`),
			},
			file_open: {
				name: 'File: open from the list',
				options: [
					dropdown('file', 'File (1 = first in the list)', numbers(MAX_FILES, 'File')),
					dropdown(
						'how',
						'Open',
						choice([
							['auto', 'Default (growing: live end, playing; finished: paused)'],
							['live', 'At the live end'],
							['start', 'From the start'],
						]),
					),
				],
				callback: async ({ options }) => this.client.send(`/isogp/file/${options.file}/${options.how}`),
			},
			file_step: this.pathAction(
				'File: next / previous',
				'file/',
				choice([
					['next', 'Next file'],
					['previous', 'Previous file'],
				]),
			),
			playlist_transport: this.pathAction('Playlist: transport and selection', 'playlist/', PLAYLIST_TRANSPORT),
			playlist_speed: this.pathAction('Playlist: speed', 'playlist/speed/', PLAYLIST_SPEEDS),
			playlist_speed_value: {
				name: 'Playlist: speed (any value)',
				options: [percent],
				callback: async ({ options }) => this.client.send('/isogp/playlist/speed', Math.round(Number(options.percent))),
			},
			playlist_marker: {
				name: 'Playlist: cue / play / select a marker',
				options: [
					dropdown(
						'command',
						'Command',
						choice([
							['playclip', 'Play'],
							['cue', 'Cue (first frame, paused)'],
							['select', 'Select'],
						]),
					),
					dropdown('marker', 'Marker', numbers(MAX_MARKERS, 'Marker')),
				],
				callback: async ({ options }) => this.client.send(`/isogp/playlist/${options.command}/${options.marker}`),
			},
			outputs: this.pathAction('Outputs: NDI and monitoring', '', OUTPUTS),
		}
	}

	feedbacks() {
		const deck = dropdown('deck', 'Player', DECKS)
		const file = dropdown('file', 'File', numbers(MAX_FILES, 'File'))
		const marker = dropdown('marker', 'Marker', numbers(MAX_MARKERS, 'Marker'))
		const flag = (name, variable, bgcolor, options = []) => ({
			type: 'boolean',
			name,
			defaultStyle: { bgcolor, color: 0xffffff },
			options,
			callback: ({ options: o }) => this.v(typeof variable === 'function' ? variable(o) : variable) === 1,
		})
		return {
			playing: flag('A player is playing', (o) => `${o.deck}_playing`, 0x00802b, [deck]),
			waiting: flag('A player waits for the buffer', (o) => `${o.deck}_waiting`, 0xcc8800, [deck]),
			live: flag('The player is at the live end', 'player_live', 0xcc0000),
			speed_is: {
				type: 'boolean',
				name: 'Speed of a player',
				defaultStyle: { bgcolor: 0x00802b, color: 0xffffff },
				options: [deck, { id: 'percent', type: 'number', label: 'Speed (%)', default: 100, min: 0, max: 200 }],
				callback: ({ options }) => this.v(`${options.deck}_speed`) === Number(options.percent),
			},
			point_a: flag('Point A is set', 'player_a', 0x1f5fbf),
			point_b: flag('Point B is set', 'player_b', 0x1f5fbf),
			repeat: flag('Repeat A-B is on', 'player_ab_loop', 0x1f5fbf),
			from_live: {
				type: 'boolean',
				name: 'Marks are counted from the live end',
				defaultStyle: { bgcolor: 0xcc8800, color: 0xffffff },
				options: [],
				callback: () => this.v('player_from') === 'live',
			},
			auto_next: flag('Playlist: automatic next is on', 'playlist_auto', 0xcc8800),
			loop_list: flag('Playlist: loop is on', 'playlist_loop', 0xcc8800),
			ndi: flag('NDI output is on', (o) => `${o.deck}_ndi`, 0xcc0000, [deck]),
			monitor: {
				type: 'boolean',
				name: 'Monitoring a player',
				defaultStyle: { bgcolor: 0x00802b, color: 0xffffff },
				options: [deck],
				callback: ({ options }) => this.v('monitor') === options.deck,
			},
			file_status: {
				type: 'boolean',
				name: 'State of a file in the list',
				defaultStyle: { bgcolor: 0xcc0000, color: 0xffffff },
				options: [file, dropdown('status', 'State', FILE_STATES.map((s) => ({ id: s, label: s })))],
				callback: ({ options }) => this.v(`file_${options.file}_status`) === options.status,
			},
			file_open: {
				type: 'boolean',
				name: 'The file is open in the player',
				defaultStyle: { bgcolor: 0xe8842a, color: 0x000000 },
				options: [file],
				callback: ({ options }) => this.v('player_filenumber') === Number(options.file),
			},
			marker_current: {
				type: 'boolean',
				name: 'The marker is in the playlist player',
				defaultStyle: { bgcolor: 0x00802b, color: 0xffffff },
				options: [marker],
				callback: ({ options }) => this.v('playlist_current') === Number(options.marker),
			},
		}
	}

	variables() {
		const defs = {
			online: { name: 'Connection to ISO GrowingPlayer (1 = answers)' },
			version: { name: 'ISO GrowingPlayer version' },
			folder: { name: 'Source folder' },
			files: { name: 'Number of files in the list' },
			monitor: { name: 'Monitoring: player, playlist or off' },
		}
		const add = (id, name) => {
			defs[id] = { name }
		}
		for (const [deck, title] of [
			['player', 'Player'],
			['playlist', 'Playlist player'],
		]) {
			add(`${deck}_state`, `${title}: state (EMPTY, LOADING, PAUSED, PLAYING, BUFFER, END)`)
			add(`${deck}_playing`, `${title}: playing (1/0)`)
			add(`${deck}_waiting`, `${title}: waiting for the buffer (1/0)`)
			add(`${deck}_speed`, `${title}: speed (%)`)
			add(`${deck}_ndi`, `${title}: NDI on (1/0)`)
		}
		for (const [id, name] of [
			['file', 'open file'],
			['filenumber', 'number of the open file in the list'],
			['channel', 'channel'],
			['time', 'time of day of the frame'],
			['position', 'position (timecode)'],
			['seconds', 'position (seconds)'],
			['duration', 'playable length (timecode)'],
			['length', 'playable length (seconds)'],
			['growing', 'the file is being recorded (1/0)'],
			['live', 'playing at the live end (1/0)'],
			['buffer', 'seconds behind the end'],
			['buffer_need', 'required buffer (seconds)'],
			['a', 'point A set (1/0)'],
			['b', 'point B set (1/0)'],
			['ab_loop', 'repeat A-B (1/0)'],
			['from', 'marks counted from playhead or live'],
			['custom_1', 'length of C1 (s)'],
			['custom_2', 'length of C2 (s)'],
			['custom_3', 'length of C3 (s)'],
			['custom_4', 'length of C4 (s)'],
		])
			add(`player_${id}`, `Player: ${name}`)
		for (const [id, name] of [
			['count', 'number of markers'],
			['current', 'marker in the playlist player'],
			['selected', 'selected marker'],
			['auto', 'automatic next (1/0)'],
			['loop', 'loop (1/0)'],
			['name', 'name of the current marker'],
			['position', 'position in the marker'],
			['left', 'time left in the marker'],
		])
			add(`playlist_${id}`, `Playlist: ${name}`)
		for (let n = 1; n <= MAX_FILES; n++)
			for (const id of ['name', 'channel', 'status', 'start', 'duration', 'seconds']) add(`file_${n}_${id}`, `File ${n}: ${id}`)
		for (let n = 1; n <= MAX_MARKERS; n++)
			for (const id of ['name', 'channel', 'length', 'speed']) add(`playlist_${n}_${id}`, `Marker ${n}: ${id}`)
		return defs
	}
}
