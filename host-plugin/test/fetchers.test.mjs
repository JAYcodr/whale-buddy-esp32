import { describe, it, before, after, beforeEach, afterEach } from 'node:test';
import assert from 'node:assert/strict';
import { mkdtemp, mkdir, rm, stat, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

let fakeHome = '';
let origHome;
let origDsKey;
let origFetch;
let fetchers;

function jsonResponse(body, status = 200) {
  return {
    ok: status >= 200 && status < 300,
    status,
    async json() { return body; },
    async text() { return JSON.stringify(body); },
  };
}

function textResponse(body, status = 200) {
  return {
    ok: status >= 200 && status < 300,
    status,
    async text() { return body; },
    async json() { return JSON.parse(body); },
  };
}

describe('Quota & ModelDial fetchers', () => {
  before(async () => {
    origHome = process.env.HOME;
    origDsKey = process.env.DEEPSEEK_API_KEY;
    origFetch = globalThis.fetch;
    fakeHome = await mkdtemp(join(tmpdir(), 'nova-fetchers-'));
    process.env.HOME = fakeHome;
    delete process.env.DEEPSEEK_API_KEY;
    // 在改完 HOME 后再动态导入，确保 STATE_DIR / CACHE_FILE 全部指向临时目录。
    fetchers = await import(`../lib/fetchers.js?case=${Date.now()}`);
  });

  after(async () => {
    globalThis.fetch = origFetch;
    if (origHome === undefined) delete process.env.HOME;
    else process.env.HOME = origHome;
    if (origDsKey === undefined) delete process.env.DEEPSEEK_API_KEY;
    else process.env.DEEPSEEK_API_KEY = origDsKey;
    if (fakeHome) await rm(fakeHome, { recursive: true, force: true });
  });

  beforeEach(async () => {
    delete process.env.DEEPSEEK_API_KEY;
    await rm(join(fakeHome, '.dsh'), { recursive: true, force: true });
    await rm(join(fakeHome, '.local'), { recursive: true, force: true });
  });

  afterEach(() => {
    globalThis.fetch = origFetch;
  });

  it('DeepSeek: handles no-key, balance parse, 401 reauth without retry, and stale cache fallback', async () => {
    const cache = { quota: {} };
    const noKey = await fetchers.fetchDeepSeekCard(cache, null);
    assert.deepEqual(noKey, { id: 'ds', name: 'DeepSeek', kind: 'na', why: 'no-key', age: 0 });

    let calls = 0;
    globalThis.fetch = async () => {
      calls += 1;
      return jsonResponse({
        balance_infos: [{ total_balance: '128.40', currency: 'CNY' }],
      });
    };
    const creds = { get: (k) => (k === 'DEEPSEEK_API_KEY' ? 'sk-test-ds' : '') };
    const okCard = await fetchers.fetchDeepSeekCard(cache, creds);
    assert.equal(calls, 1);
    assert.deepEqual(okCard, {
      id: 'ds', name: 'DeepSeek', kind: 'bal', val: 128.4, cur: 'CNY', age: 0,
    });
    assert.ok(cache.quota.ds?.at > 0);

    // 401 必须立即报 reauth，不重试浪费时间。
    calls = 0;
    globalThis.fetch = async () => {
      calls += 1;
      return jsonResponse({ error: 'unauthorized' }, 401);
    };
    const authFail = await fetchers.fetchDeepSeekCard(cache, creds);
    assert.equal(calls, 1);
    assert.deepEqual(authFail, { id: 'ds', name: 'DeepSeek', kind: 'na', why: 'reauth', age: 0 });

    // 网络/500 异常时回退到旧缓存并带 ageSec；无缓存则报 fetch-err。
    cache.quota.ds.at = Date.now() - 45_000;
    globalThis.fetch = async () => jsonResponse({}, 503);
    const stale = await fetchers.fetchDeepSeekCard(cache, creds);
    assert.equal(stale.kind, 'bal');
    assert.equal(stale.val, 128.4);
    assert.ok(stale.age >= 44 && stale.age <= 47);

    const coldErr = await fetchers.fetchDeepSeekCard({ quota: {} }, creds);
    assert.deepEqual(coldErr, { id: 'ds', name: 'DeepSeek', kind: 'na', why: 'fetch-err', age: 0 });
  });

  it('OpenCode: reads auth.json key, maps weekly/monthly bars, and handles 403 reauth', async () => {
    const authDir = join(fakeHome, '.local', 'share', 'opencode');
    await mkdir(authDir, { recursive: true });
    await writeFile(join(authDir, 'auth.json'), JSON.stringify({
      'opencode-go': { key: 'oc-secret-key' },
    }));

    const futureIso = new Date(Date.now() + 7200 * 1000).toISOString();
    globalThis.fetch = async (url, init) => {
      assert.match(String(url), /opencode\.ai\/zen\/go\/v1\/usage/);
      assert.equal(init.headers.Authorization, 'Bearer oc-secret-key');
      return jsonResponse({
        usage: {
          weekly: { percent: 72.6, resetsAt: futureIso },
          monthly: { usagePercent: 41.2, resetInSec: 86400 },
        },
      });
    };

    const cache = { quota: {} };
    const card = await fetchers.fetchOpenCodeCard(cache);
    assert.equal(card.id, 'oc');
    assert.equal(card.kind, 'win');
    assert.equal(card.bars.length, 2);
    assert.equal(card.bars[0][0], 73);
    assert.equal(card.bars[0][1], 'w');
    assert.ok(card.bars[0][2] >= 7190 && card.bars[0][2] <= 7205);
    assert.deepEqual(card.bars[1], [41, 'm', 86400]);

    globalThis.fetch = async () => jsonResponse({}, 403);
    const expired = await fetchers.fetchOpenCodeCard(cache);
    assert.deepEqual(expired, { id: 'oc', name: 'OpenCode Go', kind: 'na', why: 'reauth', age: 0 });
  });

  it('OpenDesign: saves 0600 cookie, maps windows to 5h/w bars, and isolates 401 as no-session', async () => {
    const missing = await fetchers.fetchOpenDesignCard({ quota: {} });
    assert.deepEqual(missing, { id: 'od', name: 'OpenDesign', kind: 'na', why: 'no-session', age: 0 });

    const cookiePath = fetchers.saveOpenDesignCookie('raw-token-abc');
    const st = await stat(cookiePath);
    assert.equal(st.mode & 0o777, 0o600);

    globalThis.fetch = async (url, init) => {
      assert.equal(init.headers.Cookie, '__Secure-better-auth.session_token=raw-token-abc');
      if (String(url).endsWith('/workspaces/current')) {
        return jsonResponse({ workspaceId: 'ws_42' });
      }
      assert.equal(init.headers['X-Vela-Workspace-Id'], 'ws_42');
      return jsonResponse({
        data: {
          windows: [
            { usedCredits: 62, limitCredits: 100, durationSeconds: 18000, resetsAt: Date.now() + 3600_000 },
            { usedCredits: 120, limitCredits: 100, durationSeconds: 604800, resetsAt: Date.now() + 86400_000 },
          ],
        },
      });
    };

    const cache = { quota: {} };
    const card = await fetchers.fetchOpenDesignCard(cache);
    assert.equal(card.kind, 'win');
    assert.equal(card.bars[0][0], 62);
    assert.equal(card.bars[0][1], '5h');
    assert.equal(card.bars[1][0], 100);  // 超额应钳到 100%
    assert.equal(card.bars[1][1], 'w');

    globalThis.fetch = async () => jsonResponse({}, 401);
    const reauth = await fetchers.fetchOpenDesignCard(cache);
    assert.deepEqual(reauth, { id: 'od', name: 'OpenDesign', kind: 'na', why: 'no-session', age: 0 });
  });

  it('fetchAllQuota isolates per-source failures and persists cache.json', async () => {
    process.env.DEEPSEEK_API_KEY = 'sk-env-only';
    const authDir = join(fakeHome, '.local', 'share', 'opencode');
    await mkdir(authDir, { recursive: true });
    await writeFile(join(authDir, 'auth.json'), JSON.stringify({ opencodeGo: { key: 'oc-bad' } }));

    globalThis.fetch = async (url) => {
      if (String(url).includes('deepseek.com')) {
        return jsonResponse({ balance_infos: [{ total_balance: '55.5', currency: 'USD' }] });
      }
      return jsonResponse({}, 401);
    };

    const res = await fetchers.fetchAllQuota(null);
    assert.equal(res.t, 'quota');
    assert.equal(res.cards.length, 3);
    assert.deepEqual(res.cards[0], {
      id: 'ds', name: 'DeepSeek', kind: 'bal', val: 55.5, cur: 'USD', age: 0,
    });
    assert.equal(res.cards[1].why, 'reauth');
    assert.equal(res.cards[2].why, 'no-session');

    const persisted = fetchers.loadCache();
    assert.equal(persisted.quota.ds.card.val, 55.5);
  });

  it('ModelDial: parses HTML leaderboard, falls back to radar JSON, and honors 6h TTL cache', async () => {
    const sampleHtml = `
      <table>
        <tr data-model="m1">
          <td>1</td>
          <td><a class="model-result-link">Claude Sonnet &amp; 5</a>
              <span class="effort-label">max</span>
              <span class="model-new-badge">NEW</span></td>
          <td class="score"><span>92.44</span></td>
          <td class="score"><span>91.2</span></td>
          <td class="score"><span>94.1</span></td>
          <td class="score"><span>95.0</span></td>
          <td class="score"><span>89.6</span></td>
          <td class="score"><span>88.4</span></td>
          <td class="duration-cell">58 m</td>
          <td class="cost-cell">$12.10</td>
        </tr>
        <tr data-model="m2">
          <td>2</td>
          <td><a class="model-result-link">DeepSeek V4</a>
              <span class="effort-label">xhigh</span>
              <span class="model-new-badge hidden">NEW</span></td>
          <td class="score"><span>89.6</span></td>
          <td class="score"><span>88</span></td>
          <td class="score"><span>86</span></td>
          <td class="score"><span>90</span></td>
          <td class="score"><span>85</span></td>
          <td class="score"><span>80</span></td>
          <td class="duration-cell">41s</td>
          <td class="cost-cell">$1.90</td>
        </tr>
      </table>
    `;

    let fetchCount = 0;
    globalThis.fetch = async (url) => {
      fetchCount += 1;
      if (String(url).includes('/leaderboard/coding')) return textResponse(sampleHtml, 200);
      throw new Error('should not hit radar when HTML succeeds');
    };

    const htmlPayload = await fetchers.fetchModelDialRank(true);
    assert.equal(fetchCount, 1);
    assert.equal(htmlPayload.t, 'rank');
    assert.equal(htmlPayload.rows.length, 2);
    assert.deepEqual(htmlPayload.rows[0], {
      r: 1, m: 'Claude Sonnet & 5', e: 'max', n: 1,
      s: 92.4, b: 91, a: 94, k: 95, f: 90, q: 88, d: '58m', c: '$12.10',
    });
    assert.equal(htmlPayload.rows[1].n, 0);
    assert.equal(htmlPayload.rows[1].d, '41s');

    // 6 小时内 force=false 直接命中缓存，不发网络请求。
    const cached = await fetchers.fetchModelDialRank(false);
    assert.equal(fetchCount, 1);
    assert.equal(cached.rows[0].m, 'Claude Sonnet & 5');

    // HTML 挂掉时回退到 radar JSON 接口。
    globalThis.fetch = async (url) => {
      fetchCount += 1;
      if (String(url).includes('/leaderboard/coding')) return textResponse('down', 502);
      return jsonResponse({
        overallRankings: [
          {
            rank: 1, model: 'GPT-6.2 Astra', reasoningEffort: 'high',
            overallScore: 93.15, backendScore: 92, frontendScore: 90, knowledgeScore: 96,
            elapsedMs: 3600_000, estimatedReferenceCostUsd: 18.4,
          },
        ],
      });
    };

    const fallback = await fetchers.fetchModelDialRank(true);
    assert.equal(fallback.rows.length, 1);
    assert.deepEqual(fallback.rows[0], {
      r: 1, m: 'GPT-6.2 Astra', e: 'high', n: 0,
      s: 93.2, b: 92, f: 90, k: 96, a: 0, q: 0, d: '60m', c: '$18.4',
    });

    // HTML 和 JSON 全挂时，仍能返回磁盘旧缓存而不抛异常。
    globalThis.fetch = async () => { throw new Error('offline'); };
    const offline = await fetchers.fetchModelDialRank(true);
    assert.equal(offline.rows[0].m, 'GPT-6.2 Astra');
  });
});
