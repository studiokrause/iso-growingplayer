import dgram from 'node:dgram'
import { EventEmitter } from 'node:events'
import { decode, encode } from './osc.js'

export const MAX_FILES = 16
export const MAX_MARKERS = 32

/**
 * UDP client of ISO GrowingPlayer's OSC interface. One socket both sends commands and receives the status:
 * the program answers to the address the command came from. Emits 'update' with a map {variableId: value},
 * 'online' (true/false) and 'error'.
 */
export class PlayerClient extends EventEmitter {
	constructor() {
		super()
		this.socket = null
		this.timer = null
		this.host = '127.0.0.1'
		this.port = 8100
		this.lastSeen = 0
		this.online = false
		this.values = {}
	}

	/** @param {{host:string, port:number, localPort?:number}} cfg */
	async open(cfg) {
		this.close()
		this.host = cfg.host || '127.0.0.1'
		this.port = Number(cfg.port) || 8100
		this.values = {}
		const socket = dgram.createSocket('udp4')
		this.socket = socket
		socket.on('message', (msg) => this.#onMessage(msg))
		socket.on('error', (e) => this.emit('error', e))
		await new Promise((resolve, reject) => {
			socket.once('error', reject)
			socket.bind(Number(cfg.localPort) || 0, () => {
				socket.off('error', reject)
				resolve()
			})
		})
		this.send('/isogp/status')
		// keepalive: the program forgets clients that are silent for ~20 s; this also gives the full state again
		this.timer = setInterval(() => {
			this.send('/isogp/status')
			if (this.online && Date.now() - this.lastSeen > 12000) this.#setOnline(false)
		}, 5000)
	}

	close() {
		if (this.timer) clearInterval(this.timer)
		this.timer = null
		if (this.socket) {
			try {
				this.socket.close()
			} catch {
				/* already closed */
			}
		}
		this.socket = null
		this.#setOnline(false)
	}

	send(path, ...args) {
		if (!this.socket) return
		this.socket.send(encode(path, args), this.port, this.host, (err) => {
			if (err) this.emit('error', err)
		})
	}

	#setOnline(on) {
		if (this.online === on) return
		this.online = on
		this.emit('online', on)
	}

	#onMessage(msg) {
		const changed = {}
		for (const m of decode(msg)) {
			const key = variableId(m.path)
			if (!key || m.args.length === 0) continue
			// floats arrive as 32-bit values: 2.5 stays 2.5, 8.9200000762939 becomes 8.92
			const raw = m.args[0]
			const value = typeof raw === 'number' && !Number.isInteger(raw) ? Math.round(raw * 100) / 100 : raw
			if (this.values[key] !== value) {
				this.values[key] = value
				changed[key] = value
			}
		}
		this.lastSeen = Date.now()
		this.#setOnline(true)
		if (Object.keys(changed).length) this.emit('update', changed)
	}
}

/** '/isogp/file/3/name' -> 'file_3_name'; '/isogp/player/ab/loop' -> 'player_ab_loop'; null for other paths */
export function variableId(path) {
	const p = path.split('/').filter(Boolean)
	if (p[0] !== 'isogp' || p.length < 2) return null
	return p.slice(1).join('_')
}
