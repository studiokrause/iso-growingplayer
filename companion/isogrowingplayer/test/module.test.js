import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import dgram from 'node:dgram'
import { test } from 'node:test'
import { validateManifest } from '@companion-module/base/manifest'
import IsoGrowingPlayerInstance, { UpgradeScripts } from '../src/main.js'
import { PlayerClient, variableId } from '../src/client.js'
import { decode, encode } from '../src/osc.js'
import { buildPresets } from '../src/presets.js'

const json = (name) => JSON.parse(readFileSync(new URL(name, import.meta.url), 'utf8'))

test('manifest is valid and has the version of the package', () => {
	const manifest = json('../companion/manifest.json')
	validateManifest(manifest, true)
	assert.equal(manifest.version, json('../package.json').version)
	assert.ok(Array.isArray(UpgradeScripts))
})

test('OSC codec: round trip, padding, damaged data', () => {
	const b = encode('/isogp/player/state', ['PLAYING', 7, 1.5])
	assert.equal(b.length % 4, 0)
	assert.deepEqual(decode(b), [{ path: '/isogp/player/state', args: ['PLAYING', 7, 1.5] }])
	assert.deepEqual(decode(Buffer.from('abc')), [])
})

test('variable ids', () => {
	assert.equal(variableId('/isogp/file/3/name'), 'file_3_name')
	assert.equal(variableId('/isogp/player/ab/loop'), 'player_ab_loop')
	assert.equal(variableId('/isogp/playlist/12/speed'), 'playlist_12_speed')
	assert.equal(variableId('/isogp/monitor'), 'monitor')
	assert.equal(variableId('/other/x'), null)
})

test('every preset uses existing actions, feedbacks, option values and variables', () => {
	const inst = Object.create(IsoGrowingPlayerInstance.prototype)
	const actions = inst.actions()
	const feedbacks = inst.feedbacks()
	const variables = inst.variables()
	const { structure, presets } = buildPresets('isogp')
	const ids = new Set(Object.keys(presets))
	const used = new Set()
	for (const s of structure)
		for (const g of s.definitions)
			for (const p of g.presets) {
				assert.ok(ids.has(p), `group refers to missing preset ${p}`)
				used.add(p)
			}
	assert.deepEqual([...ids].filter((id) => !used.has(id)), [], 'presets outside the groups')
	assert.ok(ids.size >= 90, `${ids.size} presets`)
	const checkOptions = (where, definition, options) => {
		for (const o of definition.options) {
			const value = options[o.id]
			assert.notEqual(value, undefined, `${where}: option ${o.id} missing`)
			if (o.choices) assert.ok(o.choices.some((c) => c.id === value), `${where}: ${o.id}=${value} not among the choices`)
		}
	}
	for (const [id, p] of Object.entries(presets)) {
		for (const step of p.steps)
			for (const a of step.down) {
				assert.ok(actions[a.actionId], `${id}: unknown action ${a.actionId}`)
				checkOptions(id, actions[a.actionId], a.options)
			}
		for (const f of p.feedbacks) {
			assert.ok(feedbacks[f.feedbackId], `${id}: unknown feedback ${f.feedbackId}`)
			checkOptions(id, feedbacks[f.feedbackId], f.options)
		}
		for (const m of p.style.text.matchAll(/\$\(isogp:(\w+)\)/g)) assert.ok(variables[m[1]], `${id}: unknown variable ${m[1]}`)
	}
	for (const s of ['25', '50', '100']) {
		assert.ok(presets[`player_speed_${s}`], `player ${s} %`)
		assert.ok(presets[`playlist_speed_${s}`], `playlist ${s} %`)
	}
})

test('actions send the documented OSC paths and values', async () => {
	const server = dgram.createSocket('udp4')
	const got = []
	server.on('message', (m) => got.push(decode(m)[0]))
	await new Promise((r) => server.bind(0, '127.0.0.1', r))
	const inst = Object.create(IsoGrowingPlayerInstance.prototype)
	inst.client = new PlayerClient()
	await inst.client.open({ host: '127.0.0.1', port: server.address().port })
	const a = inst.actions()
	const run = (id, options) => a[id].callback({ options })
	await run('player_transport', { command: 'jump/-5' })
	await run('player_speed', { command: '25' })
	await run('player_speed_value', { percent: 70 })
	await run('player_ab', { command: 'ab/add' })
	await run('player_mark', { command: 'custom/2' })
	await run('player_mark_value', { seconds: 12 })
	await run('file_open', { file: '3', how: 'live' })
	await run('file_step', { command: 'next' })
	await run('playlist_transport', { command: 'selected/play' })
	await run('playlist_speed', { command: '50' })
	await run('playlist_speed_value', { percent: 33 })
	await run('playlist_marker', { command: 'playclip', marker: '4' })
	await run('outputs', { command: 'ndi/playlist/on' })
	await new Promise((r) => setTimeout(r, 300))
	inst.client.close()
	server.close()
	assert.equal(got[0].path, '/isogp/status')
	assert.deepEqual(
		got.slice(1).map((m) => [m.path, ...m.args].join(' ')),
		[
			'/isogp/player/jump/-5',
			'/isogp/player/speed/25',
			'/isogp/player/speed 70',
			'/isogp/player/ab/add',
			'/isogp/player/custom/2',
			'/isogp/player/mark/12',
			'/isogp/file/3/live',
			'/isogp/file/next',
			'/isogp/playlist/selected/play',
			'/isogp/playlist/speed/50',
			'/isogp/playlist/speed 33',
			'/isogp/playlist/playclip/4',
			'/isogp/ndi/playlist/on',
		],
	)
})

test('feedbacks read the status received from the player', async () => {
	const inst = Object.create(IsoGrowingPlayerInstance.prototype)
	inst.client = new PlayerClient()
	inst.client.values = { playlist_speed: 25, playlist_playing: 1, file_2_status: 'GROWING', playlist_current: 3, monitor: 'player' }
	const f = inst.feedbacks()
	assert.equal(f.speed_is.callback({ options: { deck: 'playlist', percent: 25 } }), true)
	assert.equal(f.playing.callback({ options: { deck: 'playlist' } }), true)
	assert.equal(f.playing.callback({ options: { deck: 'player' } }), false)
	assert.equal(f.file_status.callback({ options: { file: '2', status: 'GROWING' } }), true)
	assert.equal(f.marker_current.callback({ options: { marker: '3' } }), true)
	assert.equal(f.monitor.callback({ options: { deck: 'player' } }), true)
})
