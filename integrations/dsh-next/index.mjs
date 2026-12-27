// DSH NEXT 2.0.24-next, DeepSeek Harness 0.2.2-rc.5.
import { spawn } from 'node:child_process'
import { createHash } from 'node:crypto'
import { win32, posix } from 'node:path'

export const name = 'orbithub-voice'
export const inject = ['sessions']

export function validTarget(file, platform = process.platform) {
  if (typeof file !== 'string' || /[\x00-\x1f]/u.test(file)) return false
  if (platform === 'win32') {
    return /^[A-Za-z]:[\\/]/u.test(file) &&
      /^(?:OrbitHub|MonitorInput)\.exe$/iu.test(win32.basename(file))
  }
  return platform === 'darwin' && posix.isAbsolute(file) &&
    file.endsWith('/OrbitHub.app/Contents/MacOS/OrbitHub')
}

function titleFor(ctx, session) {
  try {
    const snapshot = ctx.get('sessionTitle')?.get(session)
    // The built-in fallback copies the beginning of the user's prompt.
    if (!['user', 'provider'].includes(snapshot?.source?.kind)) return ''
    if (typeof snapshot.title !== 'string') return ''
    const title = snapshot.title.replace(/[\p{Cc}\p{Cf}\s]+/gu, ' ').trim()
    if (title.includes('://') || /[<>]/u.test(title)) return ''
    return Array.from(title).slice(0, 40).join('')
  } catch {
    // Titles are optional. Never substitute notifications or message text.
    return ''
  }
}

export function turnListener(ctx, config, launch) {
  const pending = new WeakMap()
  const { executable, includeTitles } = config
  return (session, event) => {
    const header = session?.header
    if (!header?.id || header.origin === 'subagent') return
    if (event.type === 'turn/start') {
      pending.set(session, { turn: event.data.turn, eligible: false })
      return
    }
    const current = pending.get(session)
    if (!current) return
    if (event.type === 'user/message') {
      const source = event.data.source?.kind
      if (source === 'user' || source === 'schedule') current.eligible = true
      return
    }
    if (event.type !== 'turn/end' || current.turn !== event.data.turn) return
    pending.delete(session)
    if (!current.eligible || !Number.isSafeInteger(current.turn)) return
    const reason = event.data.reason?.kind
    const state = reason === 'completed' ? 'complete'
      : reason === 'error' || reason === 'max-tokens' ? 'failed' : null
    if (!state) return

    const title = includeTitles === true ? titleFor(ctx, session) : ''
    const id = createHash('sha256').update(JSON.stringify([header.id, current.turn]))
      .digest('hex').slice(0, 32)
    const warn = () => ctx.logger.warn('OrbitHub 语音提醒启动失败，请检查应用路径。')
    try {
      const child = launch(executable, ['--agent-event', 'dsh', state, title, id],
        { shell: false, windowsHide: true, stdio: 'ignore' })
      child.once('error', warn)
      child.unref()
    } catch {
      warn()
    }
  }
}

export function apply(ctx, config = {}) {
  if (!validTarget(config.executable)) {
    ctx.logger.warn('OrbitHub 语音提醒未启用，请在插件配置中填写应用的绝对路径。')
    return
  }
  // Cordis unbinds ctx.on automatically on plugin disposal or reload.
  ctx.on('session/event', turnListener(ctx, config, spawn))
}
