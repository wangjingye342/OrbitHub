import test from 'node:test'
import assert from 'node:assert/strict'
import { EventEmitter } from 'node:events'
import { readFileSync } from 'node:fs'
import { apply, inject, turnListener, validTarget } from './index.mjs'

const executable = 'D:\\Programs & tools\\MonitorInput\\MonitorInput.exe'
const session = (id, origin) => ({ header: { id, origin } })
const start = turn => ({ type: 'turn/start', data: { turn } })
const user = (kind = 'user') => ({
  type: 'user/message',
  data: { source: { kind }, get content() { throw Error('Must not read a prompt') } }
})
const end = (turn, kind = 'completed') => ({ type: 'turn/end', data: { turn, reason: { kind } } })

function fixture({ includeTitles = false, title, launch } = {}) {
  const calls = [], warnings = []
  const ctx = {
    get(key) {
      assert.equal(key, 'sessionTitle')
      return { get: title }
    },
    logger: { warn: msg => warnings.push(msg) }
  }
  const child = new EventEmitter()
  child.unref = () => { child.unreferenced = true }
  const emit = turnListener(ctx, { executable, includeTitles }, launch ?? ((...args) => {
    calls.push(args)
    return child
  }))
  return { ctx, calls, emit, child, warnings }
}

test('plugin manifest, default-off config and absolute path gates', () => {
  const pkg = JSON.parse(readFileSync(new URL('./package.json', import.meta.url)))
  const patch = readFileSync(new URL(pkg.dsh.bundle.patch, import.meta.url), 'utf8')
  assert.ok(patch.includes('name: ' + pkg.name))
  assert.ok(patch.includes("executable: ''") && patch.includes('includeTitles: false'))
  assert.deepEqual(inject, ['sessions'])
  assert.ok(validTarget(executable, 'win32'))
  assert.ok(validTarget('/Applications/OrbitHub.app/Contents/MacOS/OrbitHub', 'darwin'))
  for (const file of ['./OrbitHub.exe', 'MonitorInput.exe', 'C:\\path\\run.cmd',
    'C:\\dir\\OrbitHub.exe --task', '\\\\share\\OrbitHub.exe', 'C:\\bad\n\\OrbitHub.exe']) {
    assert.equal(validTarget(file, 'win32'), false)
  }
  assert.equal(validTarget('/bin/sh', 'darwin'), false)
  const { ctx, warnings } = fixture()
  apply(ctx, {})
  assert.equal(warnings.length, 1)
})

test('interleaved turns, background noise and duplicate end events', () => {
  let reads = 0
  const { calls, emit, child } = fixture({ title: () => { reads++ } })
  const a = session('one'), b = session('two'), c = session('three', 'subagent')
  for (const s of [a, b, c]) {
    emit(s, start(1))
    emit(s, user(s === b ? 'schedule' : 'user'))
    emit(s, { type: 'assistant/message', get data() { throw Error('Must not read an answer') } })
  }
  emit(a, end(2))
  emit(b, end(1, 'error'))
  emit(c, end(1))
  emit(a, end(1))
  emit(a, end(1))
  assert.equal(reads, 0)
  assert.equal(calls.length, 2)
  assert.deepEqual(calls[0][1].slice(0, 4), ['--agent-event', 'dsh', 'failed', ''])
  assert.deepEqual(calls[1][1].slice(0, 4), ['--agent-event', 'dsh', 'complete', ''])
  assert.match(calls[0][1][4], /^[0-9a-f]{32}$/)
  assert.notEqual(calls[0][1][4], calls[1][1][4])
  assert.ok(child.unreferenced)
})

test('missing start, unsupported sources, cancelled and failed turns', () => {
  const { calls, emit } = fixture()
  const s = session('opaque')
  emit(s, end(1))
  for (const [i, [source, reason]] of [['system', 'completed'], ['user', 'cancelled'],
    ['user', 'aborted'], ['user', 'max-tokens']].entries()) {
    emit(s, start(i))
    emit(s, user(source))
    emit(s, end(i, reason))
  }
  assert.equal(calls.length, 1)
  assert.equal(calls[0][1][2], 'failed')
})

test('only intentional or generated titles, sanitized and sent as one argument', () => {
  const s = session('not-spoken')
  const text = 'A & "B" $X\n\u0000\u202E中文' + '🌏'.repeat(60)
  for (const kind of ['user', 'provider', 'fallback', undefined]) {
    const title = () => ({ source: { kind }, title: text })
    const { calls, emit } = fixture({ includeTitles: true, title })
    emit(s, start(9))
    emit(s, user())
    emit(s, end(9))
    const [file, args, options] = calls[0]
    assert.equal(file, executable)
    assert.equal(args.length, 5)
    assert.deepEqual(options, { shell: false, windowsHide: true, stdio: 'ignore' })
    if (kind === 'user' || kind === 'provider') {
      assert.match(args[3], /^A & "B" \$X 中文🌏+$/u)
      assert.equal([...args[3]].length, 40)
    } else assert.equal(args[3], '')
  }
})

test('URLs and markup stay out of the command line', () => {
  for (const text of ['https://example.invalid/link', '<speak>title</speak>']) {
    const s = session('id')
    const title = () => ({ source: { kind: 'user' }, title: text })
    const { calls, emit } = fixture({ includeTitles: true, title })
    emit(s, start(1))
    emit(s, user())
    emit(s, end(1))
    assert.equal(calls[0][1][3], '')
  }
})

test('missing title service or executable never interrupts a turn', () => {
  const s = session('id')
  const { warnings, child, calls, emit } = fixture({
    includeTitles: true, title: () => { throw Error('No title service') }
  })
  emit(s, start(1))
  emit(s, user())
  emit(s, end(1))
  assert.equal(calls[0][1][3], '')
  child.emit('error', new Error('Synthetic missing file'))
  assert.equal(warnings.length, 1)
  const unavailable = fixture({ launch: () => { throw Error('Missing app') } })
  unavailable.emit(s, start(2))
  unavailable.emit(s, user())
  unavailable.emit(s, end(2))
  assert.equal(unavailable.warnings.length, 1)
})
