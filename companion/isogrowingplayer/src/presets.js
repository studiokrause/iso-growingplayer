const WHITE = 0xffffff
const BLACK = 0x000000
const RED = 0xcc0000
const AMBER = 0xcc8800
const GREEN = 0x00802b
const BLUE = 0x1f5fbf
const ORANGE = 0xe8842a
const GREY = 0x333333

/**
 * Presets (ready-made buttons) for Stream Deck.
 * @param {string} label the connection label, used in $(label:variable)
 */
export function buildPresets(label) {
	const v = (id) => `$(${label}:${id})`
	const presets = {}
	const sections = []
	const group = (id, name, ids) => ({ id, type: 'simple', name, presets: ids })
	const style = (bgcolor, color = WHITE) => ({ bgcolor, color })
	const fb = (feedbackId, options, bgcolor, color = WHITE) => ({ feedbackId, options, style: style(bgcolor, color) })

	/** Adds one button and returns its id. */
	const button = (id, name, text, actionId, options, feedbacks = [], bgcolor = GREY) => {
		presets[id] = {
			type: 'simple',
			name,
			style: { text, size: '14', color: WHITE, bgcolor },
			steps: [{ down: actionId ? [{ actionId, options }] : [], up: [] }],
			feedbacks,
		}
		return id
	}
	const command = (prefix, actionId, list) =>
		list.map(([cmd, text, feedbacks, bgcolor]) =>
			button(`${prefix}_${cmd.replace(/\//g, '_')}`, `${prefix}: ${text.replace('\n', ' ')}`, text, actionId, { command: cmd }, feedbacks, bgcolor),
		)

	// ---- player
	const playing = (deck) => fb('playing', { deck }, GREEN)
	const transport = command('player', 'player_transport', [
		['toggle', 'PLAYER\nPLAY', [playing('player'), fb('waiting', { deck: 'player' }, AMBER)]],
		['pause', 'PLAYER\nPAUSE'],
		['live', 'LIVE', [fb('live', {}, RED)]],
		['start', 'START'],
		['end', 'END'],
		['frame/back', '-1\nFRAME'],
		['frame/forward', '+1\nFRAME'],
		['jump/-5', '-5 s'],
		['jump/-1', '-1 s'],
		['jump/1', '+1 s'],
		['jump/5', '+5 s'],
	])
	// the three speeds asked for most are first: 25, 50 and back to 100 %
	const speeds = ['25', '50', '100', '0', '33', '150', '200'].map((s) =>
		button(`player_speed_${s}`, `Player speed ${s} %`, `PLAYER\n${s}%`, 'player_speed', { command: s }, [
			fb('speed_is', { deck: 'player', percent: Number(s) }, GREEN),
		]),
	)
	speeds.push(
		...command('playerspeed', 'player_speed', [
			['down', 'SPEED\n-5%'],
			['up', 'SPEED\n+5%'],
		]),
		button('player_speed_show', 'Player speed (status)', `SPEED\n${v('player_speed')}%`, null),
	)
	const ab = command('ab', 'player_ab', [
		['a', 'SET A', [fb('point_a', {}, BLUE)]],
		['b', 'SET B', [fb('point_b', {}, BLUE)]],
		['ab/clear', 'CLEAR\nA-B'],
		['ab/play', 'PLAY\nA-B'],
		['ab/loop', 'REPEAT\nA-B', [fb('repeat', {}, BLUE)]],
		['ab/add', 'ADD\nA-B', [], GREEN],
		['recmarker/previous', 'PREV\nREC MARK'],
		['recmarker/next', 'NEXT\nREC MARK'],
		['recmarker/add', 'ADD\nREC MARK', [], GREEN],
	])
	const marks = ['1', '2', '3', '5', '10', '15', '30'].map((s) =>
		button(`mark_${s}`, `Mark the last ${s} s`, `MARK\n${s} s`, 'player_mark', { command: `mark/${s}` }),
	)
	for (const n of [1, 2, 3, 4])
		marks.push(
			button(`mark_c${n}`, `Mark custom length C${n}`, `C${n}\n${v(`player_custom_${n}`)} s`, 'player_mark', { command: `custom/${n}` }, [], 0x7a4a10),
		)
	marks.push(
		button('mark_from', 'Count from playhead / live', `FROM\n${v('player_from')}`, 'player_mark', { command: 'from/toggle' }, [
			fb('from_live', {}, AMBER),
		]),
	)
	sections.push({
		id: 'player',
		name: 'Player',
		definitions: [
			group('g_transport', 'Transport', transport),
			group('g_speed', 'Speed', speeds),
			group('g_ab', 'A-B', ab),
			group('g_mark', 'Mark the last seconds', marks),
		],
	})

	// ---- playlist
	const list = command('playlist', 'playlist_transport', [
		['toggle', 'PLAYLIST\nPLAY', [playing('playlist'), fb('waiting', { deck: 'playlist' }, AMBER)]],
		['pause', 'PLAYLIST\nPAUSE'],
		['stop', 'STOP'],
		['previous', 'PREV'],
		['next', 'NEXT'],
		['auto', 'AUTO\nNEXT', [fb('auto_next', {}, AMBER)]],
		['loop', 'LOOP\nLIST', [fb('loop_list', {}, AMBER)]],
		['select/previous', 'SELECT\nPREV'],
		['select/next', 'SELECT\nNEXT'],
		['selected/cue', 'CUE\nSEL'],
		['selected/play', 'PLAY\nSEL', [], GREEN],
		['selected/toplayer', 'SEL TO\nPLAYER'],
		['selected/remove', 'REMOVE\nSEL'],
	])
	const listSpeeds = ['25', '50', '100'].map((s) =>
		button(`playlist_speed_${s}`, `Playlist speed ${s} %`, `LIST\n${s}%`, 'playlist_speed', { command: s }, [
			fb('speed_is', { deck: 'playlist', percent: Number(s) }, GREEN),
		]),
	)
	listSpeeds.push(button('playlist_speed_show', 'Playlist speed (status)', `LIST\n${v('playlist_speed')}%`, null))
	const markers = []
	for (let n = 1; n <= 16; n++)
		markers.push(
			button(`marker_${n}`, `Play marker ${n}`, `${n}\n${v(`playlist_${n}_name`)}`, 'playlist_marker', { command: 'playclip', marker: String(n) }, [
				fb('marker_current', { marker: String(n) }, GREEN),
			]),
		)
	sections.push({
		id: 'playlist',
		name: 'Playlist',
		definitions: [
			group('g_list', 'Transport and selection', list),
			group('g_listspeed', 'Speed', listSpeeds),
			group('g_markers', 'Markers', markers),
		],
	})

	// ---- files
	const files = []
	for (let n = 1; n <= 16; n++)
		files.push(
			button(
				`file_${n}`,
				`Open file ${n}`,
				`${v(`file_${n}_channel`)}\n${v(`file_${n}_duration`)}`,
				'file_open',
				{ file: String(n), how: 'auto' },
				[
					fb('file_status', { file: String(n), status: 'GROWING' }, 0x660000),
					fb('file_status', { file: String(n), status: 'BUFFER' }, AMBER),
					fb('file_status', { file: String(n), status: 'NO DATA' }, 0x7a4a10),
					fb('file_open', { file: String(n) }, ORANGE, BLACK),
				],
			),
		)
	files.push(
		...command('files', 'file_step', [
			['previous', 'PREV\nFILE'],
			['next', 'NEXT\nFILE'],
		]),
	)
	sections.push({ id: 'files', name: 'Files', definitions: [group('g_files', 'Files of the list', files)] })

	// ---- outputs and status
	const outputs = command('out', 'outputs', [
		['ndi/player/toggle', 'NDI\nPLAYER', [fb('ndi', { deck: 'player' }, RED)]],
		['ndi/playlist/toggle', 'NDI\nPLAYLIST', [fb('ndi', { deck: 'playlist' }, RED)]],
		['monitor/player', 'LISTEN\nPLAYER', [fb('monitor', { deck: 'player' }, GREEN)]],
		['monitor/playlist', 'LISTEN\nLIST', [fb('monitor', { deck: 'playlist' }, GREEN)]],
		['monitor/off', 'LISTEN\nOFF'],
	])
	const status = [
		button('info_player', 'Status: player position', `${v('player_channel')}\n${v('player_position')}`, null, undefined, [fb('live', {}, RED)]),
		button('info_buffer', 'Status: live buffer', `BUFFER\n${v('player_buffer')} s`, null, undefined, [fb('waiting', { deck: 'player' }, AMBER)]),
		button('info_playlist', 'Status: playlist', `${v('playlist_name')}\n${v('playlist_left')}`, null, undefined, [playing('playlist')]),
		button('info_files', 'Status: files', `FILES\n${v('files')}`, null),
		button('info_version', 'Status: version', `ISO GP\n${v('version')}`, null),
	]
	sections.push({
		id: 'outputs',
		name: 'Outputs and status',
		definitions: [group('g_outputs', 'NDI and monitoring', outputs), group('g_status', 'Status', status)],
	})

	return { structure: sections, presets }
}
