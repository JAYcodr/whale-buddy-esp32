import { describe, it } from 'node:test';
import assert from 'node:assert/strict';
import { createTextInjector } from '../lib/inject.js';

describe('Cursor text injector (inject.js)', () => {
  it('saves clipboard, pastes via Cmd+V, and restores previous clipboard content', async () => {
    let clipboard = 'original-clip';
    const calls = [];
    const inject = createTextInjector({
      restoreDelayMs: 5,
      runCmd: async (cmd, args, opts = {}) => {
        calls.push({ cmd, args, input: opts.input });
        if (cmd === 'pbpaste') return { code: 0, stdout: clipboard, stderr: '' };
        if (cmd === 'pbcopy') {
          clipboard = String(opts.input ?? '');
          return { code: 0, stdout: '', stderr: '' };
        }
        if (cmd === 'osascript') {
          assert.equal(clipboard, '你好世界');
          return { code: 0, stdout: '', stderr: '' };
        }
        throw new Error(`unexpected cmd ${cmd}`);
      },
    });

    const res = await inject('你好世界');
    assert.deepEqual(res, { ok: true });
    assert.equal(clipboard, 'original-clip');
    assert.deepEqual(calls.map((c) => c.cmd), ['pbpaste', 'pbcopy', 'osascript', 'pbcopy']);
  });

  it('maps macOS Accessibility denial to a readable error and still restores clipboard', async () => {
    let clipboard = 'keep-me';
    const inject = createTextInjector({
      restoreDelayMs: 0,
      runCmd: async (cmd, _args, opts = {}) => {
        if (cmd === 'pbpaste') return { code: 0, stdout: clipboard, stderr: '' };
        if (cmd === 'pbcopy') {
          clipboard = String(opts.input ?? '');
          return { code: 0, stdout: '', stderr: '' };
        }
        if (cmd === 'osascript') {
          const err = new Error('osascript failed');
          err.stderr = 'execution error: System Events got an error: osascript is not allowed to send keystrokes. (1002)';
          throw err;
        }
        throw new Error(`unexpected cmd ${cmd}`);
      },
    });

    const res = await inject('测试权限');
    assert.deepEqual(res, { ok: false, err: '未授权辅助功能' });
    assert.equal(clipboard, 'keep-me');
  });

  it('rejects empty/whitespace text without touching clipboard', async () => {
    let called = false;
    const inject = createTextInjector({
      runCmd: async () => {
        called = true;
        return { code: 0, stdout: '', stderr: '' };
      },
    });
    const res = await inject('   \n  ');
    assert.deepEqual(res, { ok: false, err: '文本为空' });
    assert.equal(called, false);
  });

  it('serializes concurrent injections so clipboards never interleave', async () => {
    let clipboard = 'base';
    const events = [];
    const inject = createTextInjector({
      restoreDelayMs: 10,
      runCmd: async (cmd, _args, opts = {}) => {
        if (cmd === 'pbpaste') {
          events.push(`paste:${clipboard}`);
          return { code: 0, stdout: clipboard, stderr: '' };
        }
        if (cmd === 'pbcopy') {
          clipboard = String(opts.input ?? '');
          events.push(`copy:${clipboard}`);
          return { code: 0, stdout: '', stderr: '' };
        }
        if (cmd === 'osascript') {
          await new Promise((r) => setTimeout(r, 10));
          events.push(`send:${clipboard}`);
          return { code: 0, stdout: '', stderr: '' };
        }
        throw new Error(`unexpected cmd ${cmd}`);
      },
    });

    const [r1, r2] = await Promise.all([inject('第一句'), inject('第二句')]);
    assert.deepEqual(r1, { ok: true });
    assert.deepEqual(r2, { ok: true });
    assert.equal(clipboard, 'base');
    assert.deepEqual(events, [
      'paste:base',
      'copy:第一句',
      'send:第一句',
      'copy:base',
      'paste:base',
      'copy:第二句',
      'send:第二句',
      'copy:base',
    ]);
  });
});
