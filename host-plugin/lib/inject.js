import { spawn } from 'node:child_process';

const DEFAULT_TIMEOUT_MS = 3000;
const DEFAULT_RESTORE_DELAY_MS = 250;
const PASTE_APPLESCRIPT = 'tell application "System Events" to keystroke "v" using command down';

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, Math.max(0, ms)));
}

function defaultRunCmd(cmd, args, opts = {}) {
  const timeoutMs = Number(opts.timeoutMs ?? DEFAULT_TIMEOUT_MS);
  const input = opts.input ?? null;
  return new Promise((resolve, reject) => {
    const child = spawn(cmd, args, { stdio: ['pipe', 'pipe', 'pipe'] });
    const stdoutChunks = [];
    const stderrChunks = [];
    let settled = false;
    let timer = null;

    const finish = (err, result) => {
      if (settled) return;
      settled = true;
      if (timer) clearTimeout(timer);
      if (err) reject(err);
      else resolve(result);
    };

    if (timeoutMs > 0) {
      timer = setTimeout(() => {
        try {
          child.kill('SIGKILL');
        } catch {
          // ignore kill failure
        }
        const err = new Error('command timeout');
        err.code = 'ETIMEDOUT';
        err.killed = true;
        finish(err);
      }, timeoutMs);
    }

    child.stdout.on('data', (chunk) => stdoutChunks.push(chunk));
    child.stderr.on('data', (chunk) => stderrChunks.push(chunk));
    child.on('error', (err) => finish(err));
    child.on('close', (code) => {
      const stdout = Buffer.concat(stdoutChunks).toString('utf8');
      const stderr = Buffer.concat(stderrChunks).toString('utf8');
      if (code === 0) {
        finish(null, { code: 0, stdout, stderr });
      } else {
        const err = new Error(stderr.trim() || `${cmd} exited with code ${code}`);
        err.code = code;
        err.stdout = stdout;
        err.stderr = stderr;
        finish(err);
      }
    });

    if (input !== null) {
      child.stdin.end(String(input), 'utf8');
    } else {
      child.stdin.end();
    }
  });
}

function classifyInjectError(err) {
  const detail = `${err?.stderr || ''} ${err?.message || ''}`;
  if (
    detail.includes('1002') ||
    detail.includes('not allowed to send keystrokes') ||
    detail.includes('Assistive') ||
    detail.includes('辅助功能')
  ) {
    return '未授权辅助功能';
  }
  if (err?.code === 'ETIMEDOUT' || err?.killed || /timeout/i.test(detail)) {
    return '粘贴超时';
  }
  const msg = String(err?.stderr || err?.message || '注入失败')
    .replace(/[\r\n]+/g, ' ')
    .trim();
  return msg ? msg.slice(0, 48) : '注入失败';
}

/**
 * 创建串行剪贴板注入器：
 * 备份当前剪贴板 -> 写入目标文本 -> Cmd+V 粘贴 -> 延迟恢复原剪贴板。
 */
export function createTextInjector(opts = {}) {
  const runCmd = typeof opts.runCmd === 'function' ? opts.runCmd : defaultRunCmd;
  const defaultRestoreDelayMs = Number(opts.restoreDelayMs ?? DEFAULT_RESTORE_DELAY_MS);
  const defaultTimeoutMs = Number(opts.timeoutMs ?? DEFAULT_TIMEOUT_MS);
  let queue = Promise.resolve();

  async function runOnce(text, callOpts = {}) {
    const value = String(text ?? '');
    if (!value.trim()) {
      return { ok: false, err: '文本为空' };
    }
    const timeoutMs = Number(callOpts.timeoutMs ?? defaultTimeoutMs);
    const restoreDelayMs = Number(callOpts.restoreDelayMs ?? defaultRestoreDelayMs);

    let prevClipboard = '';
    try {
      const prev = await runCmd('pbpaste', [], { timeoutMs });
      if (typeof prev?.stdout === 'string') prevClipboard = prev.stdout;
    } catch {
      prevClipboard = '';
    }

    try {
      await runCmd('pbcopy', [], { input: value, timeoutMs });
      await runCmd('osascript', ['-e', PASTE_APPLESCRIPT], { timeoutMs });
      if (restoreDelayMs > 0) await sleep(restoreDelayMs);
      return { ok: true };
    } catch (err) {
      return { ok: false, err: classifyInjectError(err) };
    } finally {
      try {
        await runCmd('pbcopy', [], { input: prevClipboard, timeoutMs });
      } catch {
        // 尽力恢复剪贴板，不覆盖主路径结果
      }
    }
  }

  return function injectText(text, callOpts = {}) {
    const task = queue.then(() => runOnce(text, callOpts));
    queue = task.catch(() => {});
    return task;
  };
}

const defaultInjector = createTextInjector();

export function injectTextToCursor(text, opts = {}) {
  if (opts && (opts.runCmd || opts.restoreDelayMs !== undefined || opts.timeoutMs !== undefined)) {
    return createTextInjector(opts)(text, opts);
  }
  return defaultInjector(text, opts);
}
