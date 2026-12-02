#!/usr/bin/env node
// 工具审批链路「曾为已知缺陷」的期望行为测试 —— 修绿后保留作对照，可进主回归。
//
// 跑法（期望全绿）：
//   node --test tools/approval.known-issues.mjs
//
// 配套主测：host-plugin/test/approval.test.mjs
import { describe, it } from 'node:test';
import assert from 'node:assert/strict';
import { EventEmitter } from 'node:events';
import { createNovaBridge } from '../host-plugin/lib/bridge.js';

function mockClient() {
  const emitter = new EventEmitter();
  const published = [];
  return Object.assign(emitter, {
    connected: true,
    published,
    subscribe() {},
    publish(topic, payload, opts) {
      published.push({ topic, payload: JSON.parse(payload), opts });
    },
    end() {
      this.connected = false;
    },
  });
}

function harness(overrides = {}) {
  const client = mockClient();
  const bridge = createNovaBridge({
    brokerUrl: 'mqtt://127.0.0.1:1883',
    mqttConnect: () => client,
    fallbackMs: 20,
    deviceApproval: 'prefer',
    powerLogEnabled: false,
    tokensEnabled: false,
    synthesizeSpeech: async () => Buffer.alloc(64, 1),
    choreoGenerator: async () => null,
    fetchAllQuota: async () => null,
    fetchModelDialRank: async () => null,
    ...overrides,
  });
  bridge.start();
  client.emit('message', 'nova/D1/hello', Buffer.from(JSON.stringify({ online: true })));
  return { client, bridge };
}

const approvals = (client) => client.published.filter((p) => p.topic.endsWith('/approval'));
const ends = (client) => client.published.filter((p) => p.topic.endsWith('/approval_end'));
const apIdOf = (client) => approvals(client).at(-1).payload.id;
const up = (client, id, data) =>
  client.emit('message', `nova/${id}/up`, Buffer.from(JSON.stringify(data)));

describe('approval: expected behavior (formerly known issues)', () => {
  it('strips newlines and ANSI escapes before showing a command on the device', async () => {
    const { client, bridge } = harness();
    try {
      const pending = bridge.onApprovalRequest(
        { toolName: 'Bash', reason: '会删 6 个录音\n\x1b[31m危险' },
        async () => 'desktop-dialog',
      );
      const reason = approvals(client).at(-1).payload.reason;
      assert.ok(!reason.includes('\n') && !reason.includes('\x1b'), 'reason 不应含控制字符');
      up(client, 'D1', { evt: 'decision', id: apIdOf(client), accept: false });
      await pending;
    } finally {
      bridge.stop();
    }
  });

  it('clears the popup on every device after any one of them decides', async () => {
    const { client, bridge } = harness();
    try {
      client.emit('message', 'nova/D2/hello', Buffer.from(JSON.stringify({ online: true })));
      const pending = bridge.onApprovalRequest({ toolName: 'Bash' }, async () => 'desktop-dialog');
      up(client, 'D1', { evt: 'decision', id: apIdOf(client), accept: true });
      await pending;
      assert.ok(
        ends(client).some((m) => m.topic === 'nova/D2/approval_end'),
        'D2 也应收到 approval_end',
      );
    } finally {
      bridge.stop();
    }
  });

  it('ignores a decision coming from a device that never received the approval', async () => {
    const { client, bridge } = harness();
    try {
      const pending = bridge.onApprovalRequest({ toolName: 'Bash' }, async () => 'desktop-dialog');
      up(client, 'D9', { evt: 'decision', id: apIdOf(client), accept: true });
      // 越权 decision 丢弃后无人授权 → TTL 自动拒绝（不再回落本机对话框）。
      assert.equal(await pending, 'rejected', '越权 decision 不应放行危险工具');
    } finally {
      bridge.stop();
    }
  });

  it('clears pending approvals as soon as the broker connection drops', async () => {
    const { client, bridge } = harness();
    try {
      const pending = bridge.onApprovalRequest({ toolName: 'Bash' }, async () => 'desktop-dialog');
      client.emit('offline');
      assert.ok(ends(client).length > 0, '掉线时应立刻发 approval_end 清场');
      assert.equal(await pending, 'rejected');
    } finally {
      bridge.stop();
    }
  });
});
