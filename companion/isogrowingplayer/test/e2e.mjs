// End-to-end check against a running ISO GrowingPlayer with OSC on and a folder with a recording of at least 15 s:
//   node test/e2e.mjs [port]
// Uses the module's own client and actions, so it checks the same code path as Companion does.
import IsoGrowingPlayerInstance from '../src/main.js'
import { PlayerClient } from '../src/client.js'

const port = Number(process.argv[2] || 18102)
const c = new PlayerClient()
const inst = Object.create(IsoGrowingPlayerInstance.prototype)
inst.client = c
const actions = inst.actions()
const run = (id, options) => actions[id].callback({ options })
let bad = 0
const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const check = (what, ok, got = '') => {
	console.log(`${ok ? 'ok   ' : 'BLAD '} ${what} ${got}`)
	if (!ok) bad++
}
const until = async (fn, ms = 10000) => {
	const t = Date.now()
	while (Date.now() - t < ms) {
		if (fn()) return true
		await sleep(100)
	}
	return false
}
await c.open({ host: '127.0.0.1', port })
check('connected, version and files', await until(() => c.online && c.values.files >= 1 && c.values.file_1_seconds > 14, 20000), `v${c.values.version} files=${c.values.files}`)
await run('file_open', { file: '1', how: 'start' })
check('file opened from the start', await until(() => c.values.player_filenumber === 1 && c.values.player_state === 'PAUSED'), `${c.values.player_state} ${c.values.player_file}`)
await run('player_transport', { command: 'play' })
check('play', await until(() => c.values.player_playing === 1))
for (const s of ['25', '50', '100']) {
	await run('player_speed', { command: s })
	check(`player speed ${s} %`, await until(() => c.values.player_speed === Number(s)), c.values.player_speed)
}
await run('player_transport', { command: 'pause' })
c.send('/isogp/player/seek', 8)
await sleep(400)
await run('player_mark', { command: 'mark/3' })
await run('player_mark', { command: 'mark/5' })
await run('player_mark_value', { seconds: 2 })
check('three markers', await until(() => c.values.playlist_count === 3), c.values.playlist_count)
check('marker name and length', c.values.playlist_1_name === 'M001' && c.values.playlist_1_length === 3, `${c.values.playlist_1_name} ${c.values.playlist_1_length}`)
await run('playlist_marker', { command: 'cue', marker: '1' })
check('marker 1 cued', await until(() => c.values.playlist_current === 1 && c.values.playlist_state === 'PAUSED'))
await run('playlist_speed', { command: '25' })
await run('playlist_transport', { command: 'play' })
check('playlist plays at 25 %', await until(() => c.values.playlist_playing === 1 && c.values.playlist_speed === 25), c.values.playlist_speed)
await run('playlist_transport', { command: 'next' })
check('next marker keeps 25 %', await until(() => c.values.playlist_current === 2 && c.values.playlist_speed === 25), `${c.values.playlist_current} ${c.values.playlist_speed}`)
await run('playlist_speed', { command: '50' })
check('playlist speed 50 %', await until(() => c.values.playlist_speed === 50), c.values.playlist_speed)
await run('playlist_speed', { command: '100' })
check('playlist back to 100 %', await until(() => c.values.playlist_speed === 100), c.values.playlist_speed)
await run('playlist_transport', { command: 'stop' })
check('stop', await until(() => c.values.playlist_state === 'PAUSED'), c.values.playlist_state)
await run('player_ab', { command: 'a' })
check('point A', await until(() => c.values.player_a === 1))
await run('playlist_transport', { command: 'loop' })
check('loop switched on', await until(() => c.values.playlist_loop === 1), c.values.playlist_loop)
c.close()
console.log(`errors: ${bad}`)
process.exit(bad)
