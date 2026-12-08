// Galaxy Vita 3.1 server, worker, budget, held-poll abort, and liveStats telemetry tests.
import { describe, it, expect } from 'vitest';
import { makeSmg, smgSignUp, ep, roomOf } from '../smg-helpers.js';
import { createBudget, SAVE_EVERY } from '../../src/core/budget.js';
import { liveStats, LIVE_CACHE_MS } from '../../src/core/rooms4.js';

const DAY = 86400_000;
const cal = { dayIndex: (t) => Math.floor(t / DAY), secondsToMidnight: (t) => Math.ceil((DAY - (t % DAY)) / 1000) };
const budgetCfg = { dailyBudget: 100000, liveReservePct: 20, objectBudget: 100000, abuse: {}, reserve: {} };

async function freshWorker(doFetch) {
  const mod = await import('../../src/worker.js?g31=' + Math.random());
  const env = {
    SERVICE_GAME: 'smg',
    ADMIN_TOKEN: 'B'.repeat(43),
    GAME: {
      idFromName: () => 'id',
      get: () => ({ fetch: doFetch }),
    },
  };
  return { worker: mod.default, env };
}

const mkReq = (path, method = 'GET', headers = {}, signal) =>
  new Request(`https://galaxy.psvita.dev${path}`, {
    method,
    headers: { 'x-msc-game': 'smg', 'x-msc-app': '3.1.0', ...headers },
    ...(signal ? { signal } : {}),
  });

describe('Galaxy 3.1 server & worker fixes', () => {
  it('overAnswer() clears st.until on UTC midnight rollover even when retry-after extended past midnight', async () => {
    const calls = [];
    let mode = 'hard';
    const { worker, env } = await freshWorker(async (req) => {
      calls.push(new URL(req.url).pathname);
      if (mode === 'ok') return new Response('{"ok":true}', { status: 200, headers: { 'content-type': 'application/json' } });
      return new Response(JSON.stringify({
        error: { code: 'over_budget', message: 'Busy', retryAfterSec: 60 },
      }), {
        status: 503,
        headers: {
          'content-type': 'application/json',
          'retry-after': '60',
          'x-msc-budget': mode === 'hard' ? 'over' : 'new-over',
        },
      });
    });

    const tok = 'Bearer ' + 'A'.repeat(43);
    const origNow = Date.now;
    const beforeMidnight = 10 * DAY - 30_000; // 23:59:30Z -> retry-after 60 extends to 00:00:30Z
    const stillToday = 10 * DAY - 10_000;     // 23:59:50Z -> cached
    const afterMidnight = 10 * DAY + 1_000;   // 00:00:01Z -> new UTC day, even though < st.until!

    try {
      Date.now = () => beforeMidnight;
      const r1 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(r1.status).toBe(503);
      expect(calls.length).toBe(1);

      Date.now = () => stillToday;
      const r2 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(r2.status).toBe(503);
      expect(r2.headers.get('x-msc-budget')).toBe('over');
      expect(calls.length).toBe(1);

      // Cross UTC midnight before st.until (00:00:30Z): must forward immediately instead of serving stale 503
      Date.now = () => afterMidnight;
      mode = 'ok';
      const r3 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(r3.status).toBe(200);
      expect(calls.length).toBe(2);

      // Same midnight rollover check for over.soft
      mode = 'soft';
      Date.now = () => 11 * DAY - 20_000; // 23:59:40Z
      const s1 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(s1.status).toBe(503);
      expect(calls.length).toBe(3);

      Date.now = () => 11 * DAY + 5_000; // 00:00:05Z (before 00:00:40Z st.until)
      mode = 'ok';
      const s2 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
      expect(s2.status).toBe(200);
      expect(calls.length).toBe(4);
    } finally {
      Date.now = origNow;
    }
  });

  it('over.soft emits x-msc-budget: new-over while over.hard emits over', async () => {
    const { worker, env } = await freshWorker(async () => new Response(JSON.stringify({
      error: { code: 'over_budget', message: 'Busy', retryAfterSec: 120 },
    }), {
      status: 503,
      headers: { 'content-type': 'application/json', 'retry-after': '120', 'x-msc-budget': 'new-over' },
    }));

    const tok = 'Bearer ' + 'C'.repeat(43);
    const r1 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
    expect(r1.status).toBe(503);
    expect(r1.headers.get('x-msc-budget')).toBe('new-over');

    // Subsequent request is answered from over.soft cache and must preserve 'new-over'
    const r2 = await worker.fetch(mkReq('/v1/rooms/public', 'GET', { Authorization: tok }), env);
    expect(r2.status).toBe(503);
    expect(r2.headers.get('x-msc-budget')).toBe('new-over');
  });

  it('budget.js alarm() writes only once when st.ob - st.stored == 19 and roll() guards db.get errors', () => {
    const kv = new Map();
    const db = {
      writes: 0,
      getFail: false,
      get: (q, k) => { if (db.getFail) throw new Error('read error'); return kv.has(k) ? { value: kv.get(k) } : null; },
      run: (q, k, v) => { db.writes++; kv.set(k, v); },
    };
    const b = createBudget(db, budgetCfg, 1, cal);
    const t = 5 * DAY + 1000;

    // First request saves on settle() -> stored = 1, ob = 1, force = false, writes = 1
    b.touch(t);
    b.admit(t, false, {});
    b.settle(t);
    expect(db.writes).toBe(1);

    // 19 more touches without settle() -> ob = 20, stored = 1 -> wait: 18 more touches -> ob = 19, stored = 1 (diff 18) -> 19 more touches from stored=1 -> ob = 20!
    // Let's reach st.ob - st.stored === SAVE_EVERY - 1 (19) with force === false:
    for (let i = 0; i < SAVE_EVERY - 1; i++) {
      b.touch(t + i + 1); // after 19 touches: ob = 20, stored = 1 -> ob - stored = 19 (SAVE_EVERY - 1)
    }
    expect(db.writes).toBe(1);
    expect(b.objects()).toBe(SAVE_EVERY);

    // alarm() calls touch() (ob -> 21, diff 20 -> touch saves once, stored = 21) and must NOT save a second time!
    b.alarm(t + 60_000);
    expect(db.writes).toBe(2);
    expect(b.status(t + 60_001).objectRequests).toBe(SAVE_EVERY + 1);

    // roll() on storage read failure must not throw
    const bReadErr = createBudget(db, budgetCfg, 1, cal);
    db.getFail = true;
    expect(() => bReadErr.touch(6 * DAY)).not.toThrow();
    expect(bReadErr.objects()).toBe(1);
  });

  it('waitForRoom() aborts cleanly on AbortController.abort() without throwing or leaking waiters', async () => {
    const s = makeSmg();
    const h = await smgSignUp(s, 'Host');
    const code = (await s.call('POST', '/v1/rooms', {}, h.token)).data.code;
    const v = (await s.call('GET', `/v1/rooms/${code}`, undefined, h.token)).data.version;

    // Mid-hold abort
    const ac = new AbortController();
    const t0 = Date.now();
    const req = new Request(`https://test.invalid/v1/rooms/${code}?v=${v}&wait=10&p=1`, {
      method: 'GET',
      headers: {
        'cf-connecting-ip': '198.51.100.10',
        'x-msc-game': 'smg',
        'x-msc-app': '3.1.0',
        authorization: `Bearer ${h.token}`,
      },
      signal: ac.signal,
    });
    const pending = s.app.handle(req);
    await new Promise((r) => setTimeout(r, 40));
    expect(s.app.waiting()).toBe(1);
    ac.abort();
    const resp = await pending;
    expect(Date.now() - t0).toBeLessThan(1000);
    expect(resp.status).toBe(200);
    const body = await resp.json();
    expect(body).toMatchObject({ code, changed: false, version: v });
    expect(s.app.waiting()).toBe(0);

    // Pre-aborted signal returns immediately without registering a waiter
    const ac2 = new AbortController();
    ac2.abort();
    const t1 = Date.now();
    const req2 = new Request(`https://test.invalid/v1/rooms/${code}?v=${v}&wait=10&p=1`, {
      method: 'GET',
      headers: {
        'cf-connecting-ip': '198.51.100.11',
        'x-msc-game': 'smg',
        'x-msc-app': '3.1.0',
        authorization: `Bearer ${h.token}`,
      },
      signal: ac2.signal,
    });
    const resp2 = await s.app.handle(req2);
    expect(Date.now() - t1).toBeLessThan(500);
    expect(resp2.status).toBe(200);
    expect(s.app.waiting()).toBe(0);
  });

  it('liveStats() uses 5s cache (while keeping online live from c.seen/c.online), computes all fields, and piggybacks on /v1/quick, /v1/rooms/public, and forming /v1/rooms/:code', async () => {
    const s = makeSmg();
    const a = await smgSignUp(s, 'Ana');
    const b = await smgSignUp(s, 'Ben');
    const cUser = await smgSignUp(s, 'Cam');

    // 1. /v1/quick piggybacks live (Ana creates public coop room -> open/searching=1, openRooms=1)
    const q1 = await s.call('POST', '/v1/quick', { mode: 'coop' }, a.token);
    expect(q1.status).toBe(200);
    expect(q1.data.live).toEqual({
      online: 1,
      openRooms: 1,
      searching: 1,
      inMatch: 0,
      matchesToday: 0,
      lastMatchMs: 0,
    });

    // 2. /v1/rooms/public piggybacks live
    const pubList = await s.call('GET', '/v1/rooms/public', undefined, b.token);
    expect(pubList.status).toBe(200);
    expect(pubList.data.live).toBeDefined();
    expect(pubList.data.live.online).toBe(2); // live from in-memory online even within 5s cache!
    expect(pubList.data.live.openRooms).toBe(1);

    // 3. Forming GET /v1/rooms/:code piggybacks live (both initial GET and p=1 poll)
    const formingGet = await s.call('GET', `/v1/rooms/${q1.data.code}`, undefined, a.token);
    expect(formingGet.data.live).toBeDefined();
    const formingPoll = await s.call('GET', `/v1/rooms/${q1.data.code}?v=${formingGet.data.version}&p=1`, undefined, a.token);
    expect(formingPoll.data.live).toBeDefined();

    // 4. Advance past LIVE_CACHE_MS, start a match, verify inMatch, matchesToday, lastMatchMs (minute-rounded), and absence of live when started
    s.advance(LIVE_CACHE_MS + 100);
    await s.call('POST', '/v1/rooms/join', { code: q1.data.code }, b.token);
    await s.call('POST', `/v1/rooms/${q1.data.code}/endpoint`, ep(1), a.token);
    await s.call('POST', `/v1/rooms/${q1.data.code}/endpoint`, ep(2), b.token);
    await s.call('POST', `/v1/rooms/${q1.data.code}/started`, undefined, a.token);
    await s.call('POST', `/v1/rooms/${q1.data.code}/started`, undefined, b.token);
    const startTs = s.clock.now;

    // Started GET /v1/rooms/:code must NOT carry forming-only live field
    const startedGet = await s.call('GET', `/v1/rooms/${q1.data.code}?v=0&p=1`, undefined, a.token);
    expect(startedGet.data.state).toBe('started');
    expect(startedGet.data.live).toBeUndefined();

    // Advance past 5s cache so snapshot refreshes with the started room
    s.advance(LIVE_CACHE_MS + 100);
    const pubAfter = await s.call('GET', '/v1/rooms/public', undefined, cUser.token);
    expect(pubAfter.data.live).toEqual({
      online: 3,
      openRooms: 1, // dropIn defaults to true and 2 < 4 maxMembers
      searching: 0,
      inMatch: 2,
      matchesToday: 1,
      lastMatchMs: Math.floor(startTs / 60_000) * 60_000,
    });

    // 5. Direct liveStats() unit check: 5s snapshot cache hits with 0 SQL, while c.seen stays live
    let sqlQueries = 0;
    const fakeSnap = { at: 0, day: 0 };
    const seen = new Map([[1, 1_000_000]]);
    const countingDb = {
      all: (q) => {
        sqlQueries++;
        if (q.includes('FROM rooms r')) return [{ code: 'AAAAAA', visibility: 'public', state: 'open', host_slot: 0, max_members: 4, settings_json: '{}' }];
        return [{ code: 'AAAAAA', pid: 1 }];
      },
      get: (q) => {
        sqlQueries++;
        if (q.includes('COUNT(*)')) return { n: 2 };
        return { m: 1_000_050 };
      },
    };
    const cfg = { rooms: { quietMs: 12_000, lostMs: 20_000 }, smg: { onlineMs: 60_000 } };
    const ctx = { db: countingDb, now: 1_000_100, cfg, seen, presence: new Map(), liveCache: { get: () => fakeSnap._v, set: (v) => { fakeSnap._v = v; } } };

    const s1 = liveStats(ctx, 1_000_100);
    expect(sqlQueries).toBe(4);
    expect(s1).toEqual({
      online: 1,
      openRooms: 1,
      searching: 1,
      inMatch: 0,
      matchesToday: 2,
      lastMatchMs: Math.floor(1_000_050 / 60_000) * 60_000,
    });

    // Within 5s: 0 SQL queries, yet new c.seen entry updates `online` immediately!
    seen.set(2, 1_002_000);
    const s2 = liveStats(ctx, 1_002_500);
    expect(sqlQueries).toBe(4);
    expect(s2.online).toBe(2);
    expect(s2.matchesToday).toBe(2);

    // At +5000ms: cache expires -> refreshes SQL
    const s3 = liveStats(ctx, 1_005_100);
    expect(sqlQueries).toBe(8);
    expect(s3.online).toBe(2);

    // At UTC midnight rollover (< 5000ms later!): cache invalidates immediately
    const midnight = Math.ceil(1_005_100 / DAY) * DAY;
    liveStats(ctx, midnight - 100);
    const beforeRollover = sqlQueries;
    liveStats(ctx, midnight + 100);
    expect(sqlQueries).toBe(beforeRollover + 4);
  });
});
