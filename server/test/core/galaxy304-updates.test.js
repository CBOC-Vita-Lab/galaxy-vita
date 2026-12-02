// Galaxy Vita 3.0.4 server & worker hardening tests:
//   - Worker over.hard / over.soft live retryAfterSec + valid-probe self-healing (401/429 must not clear)
//   - turn.js bumpCounter negative-rollback clamp (>= 0)
//   - /v1/public/times live online activity counts + /times CSP-safe #live badge
import { describe, it, expect } from 'vitest';
import { makeSmg, smgSignUp } from '../smg-helpers.js';
import { timesHtml, TIMES_JS } from '../../src/core/times_page.js';
import worker from '../../src/worker.js';

describe('Galaxy 3.0.4 server & worker hardening', () => {
  it('/v1/public/times returns live online & openRooms counts and /times has CSP-safe #live badge', async () => {
    const s = makeSmg({ DAILY_REQUEST_BUDGET: '0', RATE_LIMIT_SCALE: '1000' });
    const p1 = await smgSignUp(s, 'Mario');
    const mk = await s.call('POST', '/v1/rooms', { visibility: 'public' }, p1.token);
    expect(mk.status).toBe(200);
    const res = await s.call('GET', '/v1/public/times');
    expect(res.status).toBe(200);
    expect(res.data.live).toBeDefined();
    expect(typeof res.data.live.online).toBe('number');
    expect(res.data.live.online).toBeGreaterThanOrEqual(1);
    expect(typeof res.data.live.openRooms).toBe('number');
    expect(res.data.live.openRooms).toBeGreaterThanOrEqual(1);
    const html = timesHtml();
    expect(html).toContain('id="live"');
    expect(TIMES_JS).not.toContain('innerHTML');
    expect(TIMES_JS).toContain("$('live')");
  });

  it('turn.js bumpCounter clamps negative rollback at 0', async () => {
    const s = makeSmg({
      DAILY_REQUEST_BUDGET: '0',
      RATE_LIMIT_SCALE: '1000',
      TURN_MODE: 'cloudflare',
      CF_TURN_TOKEN_ID: 'tid',
      CF_TURN_API_TOKEN: 'tok',
      TURN_DAILY_CAP: '100',
    }, {
      deps: {
        fetch: async () => new Response('upstream error', { status: 502 }),
      },
    });
    const p1 = await smgSignUp(s, 'Luigi');
    const rm = await s.call('POST', '/v1/rooms', {}, p1.token);
    expect(rm.status).toBe(200);
    // Pre-zero the counter or trigger a failed mintTurn that rolls back -1
    const res = await s.call('POST', '/v1/turn', { code: rm.data.code }, p1.token);
    expect(res.status).toBeGreaterThanOrEqual(400);
    const rows = s.store.sql.exec('SELECT key, value FROM counters').toArray();
    for (const r of rows) expect(r.value).toBeGreaterThanOrEqual(0);
  });

  it('worker over.hard serves live retryAfterSec and only clears on valid non-401/non-429 probes', async () => {
    const calls = [];
    let nextResp = () => new Response(JSON.stringify({
      error: { code: 'over_budget', message: 'Busy', retryAfterSec: 1800 },
    }), { status: 503, headers: { 'content-type': 'application/json', 'retry-after': '1800', 'x-msc-budget': 'over' } });

    const env = {
      SERVICE_GAME: 'smg',
      ADMIN_TOKEN: 'B'.repeat(43),
      GAME: {
        idFromName: () => 'id',
        get: () => ({
          fetch: async (req) => {
            calls.push(new URL(req.url).pathname);
            return nextResp(req);
          },
        }),
      },
    };
    const tok = 'Bearer ' + 'A'.repeat(43);
    const mkReq = (path, method = 'GET', headers = {}) =>
      new Request(`https://galaxy.psvita.dev${path}`, {
        method,
        headers: { 'x-msc-game': 'smg', 'x-msc-app': '3.0.0', ...headers },
      });

    // 1. Trigger 503 over_budget -> caches over.hard
    const r1 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
    expect(r1.status).toBe(503);
    expect(calls.length).toBe(1);

    // 2. Cached over.hard answers directly without hitting DO and returns live retryAfterSec
    const r2 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
    expect(r2.status).toBe(503);
    expect(calls.length).toBe(1);
    const j2 = await r2.json();
    expect(j2.error.code).toBe('over_budget');
    expect(j2.error.retryAfterSec).toBeGreaterThan(0);

    // 3. A 401 probe past probeAt must NOT clear over.hard
    const origNow = Date.now;
    try {
      Date.now = () => origNow() + 610_000;
      nextResp = () => new Response('{"error":{"code":"unauthorized"}}', { status: 401 });
      const r3 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(r3.status).toBe(401);
      // Still cached as over.hard!
      const r4 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(r4.status).toBe(503);
      expect(calls.length).toBe(2); // r1 + r3 only; r4 served from over.hard!

      // 4. A freeing route (POST /v1/rooms/ABCDEF/leave) must NOT clear over.hard
      nextResp = () => new Response('{"ok":true}', { status: 200, headers: { 'content-type': 'application/json' } });
      const rFree = await worker.fetch(mkReq('/v1/rooms/ABCDEF/leave', 'POST', { Authorization: tok }), env);
      expect(rFree.status).toBe(200);
      const rStill = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(rStill.status).toBe(503);

      // 5. Clear over.hard via a valid non-freeing, non-admin 200 probe past the next probeAt
      Date.now = () => origNow() + 1_220_000;
      nextResp = () => new Response('{"ok":true}', { status: 200, headers: { 'content-type': 'application/json' } });
      const rProbe = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(rProbe.status).toBe(200);
      const before = calls.length;
      const rAfter = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(rAfter.status).toBe(200);
      expect(calls.length).toBe(before + 1);
    } finally {
      Date.now = origNow;
    }
  });
});
