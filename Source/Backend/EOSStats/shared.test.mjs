import test from "node:test";
import assert from "node:assert/strict";
import { marshall, unmarshall } from "@aws-sdk/util-dynamodb";
import { createHandlers } from "./shared.mjs";

const poolId = "ap-south-1_test", clientId = "test-client", region = "ap-south-1";
const sub = "11111111-2222-3333-4444-555555555555";
const token = claims => `header.${Buffer.from(JSON.stringify({
  iss: `https://cognito-idp.${region}.amazonaws.com/${poolId}`, client_id: clientId,
  token_use: "access", sub, ...claims })).toString("base64url")}.signature`;
const stats = { scoredElims: 4, defeats: 2, hits: 6, misses: 3, headShotElims: 1,
  highestStreak: 3, revengeElims: 1, dethroneElims: 0, showstopperElims: 0,
  gotFirstBlood: 1, matchWins: 1, matchLosses: 0 };
const result = (id = "a".repeat(32)) => ({ accessToken: token(), username: "Player", matchId: id, matchStats: { ...stats } });

function fixture() {
  const rows = new Map();
  let databaseCalls = 0;
  const dynamo = { async send(command) {
    databaseCalls++;
    await Promise.resolve();
    const input = command.input;
    const key = item => `${input.TableName}:${item.databaseid}`;
    if (command.constructor.name === "GetItemCommand") {
      const item = rows.get(key(unmarshall(input.Key)));
      return { Item: item ? marshall(structuredClone(item)) : undefined };
    }
    if (command.constructor.name === "TransactWriteItemsCommand") {
      const receipt = unmarshall(input.TransactItems[0].Put.Item);
      const player = unmarshall(input.TransactItems[1].Put.Item);
      const expected = unmarshall(input.TransactItems[1].Put.ExpressionAttributeValues)[":revision"];
      const current = rows.get(`Players:${player.databaseid}`);
      if (rows.has(`Players:${receipt.databaseid}`) || (current?.statsRevision || 0) !== expected)
        throw Object.assign(new Error(), { name: "TransactionCanceledException" });
      rows.set(`Players:${receipt.databaseid}`, receipt);
      rows.set(`Players:${player.databaseid}`, player);
      return {};
    }
    if (command.constructor.name === "PutItemCommand") {
      const item = unmarshall(input.Item);
      const current = rows.get(key(item));
      if (current?.statsRevision > item.statsRevision)
        throw Object.assign(new Error(), { name: "ConditionalCheckFailedException" });
      rows.set(key(item), item);
      return {};
    }
    throw new Error("Unexpected DynamoDB command");
  } };
  const cognito = { async send(command) {
    if (command.input.AccessToken.endsWith("forged"))
      throw Object.assign(new Error(), { name: "NotAuthorizedException" });
    return { Username: "Player", UserAttributes: [{ Name: "sub", Value: sub }, { Name: "email", Value: "test@example.com" }] };
  } };
  return { rows, handlers: createHandlers({ cognito, dynamo, poolId, clientId, region }), calls: () => databaseCalls };
}

test("missing, foreign and forged sessions cannot write", async () => {
  const f = fixture();
  for (const accessToken of [undefined, token({ client_id: "other" }), token({ iss: "foreign" }), token() + "forged"])
    assert.equal((await f.handlers.record({ ...result(), accessToken })).code, "UNAUTHORIZED");
  assert.equal(f.calls(), 0);
});

test("an account cannot submit another account's result", async () => {
  const f = fixture();
  assert.equal((await f.handlers.record({ ...result(), username: "Other" })).code, "ACCOUNT_MISMATCH");
  assert.equal(f.calls(), 0);
});

test("invalid and unfinished results cannot change totals", async () => {
  const f = fixture();
  for (const patch of [{ scoredElims: -1 }, { hits: 1.5 }, { matchWins: 0 }, { headShotElims: 20 }, { unexpected: 1 }])
    assert.equal((await f.handlers.record({ ...result(), matchStats: { ...stats, ...patch } })).code, "INVALID_RESULT");
  assert.equal(f.calls(), 0);
});

test("retries add a completed round once and preserve metadata", async () => {
  const f = fixture();
  f.rows.set(`Players:${sub}`, { databaseid: sub, email: "kept@example.com", custom: "preserve", highestStreak: 7 });
  assert.equal((await f.handlers.record(result())).duplicate, false);
  assert.equal((await f.handlers.record(result())).duplicate, true);
  const player = f.rows.get(`Players:${sub}`);
  assert.equal(player.matchWins, 1);
  assert.equal(player.scoredElims, 4);
  assert.equal(player.highestStreak, 7);
  assert.equal(player.email, "kept@example.com");
  assert.equal(player.custom, "preserve");
  assert.equal((await f.handlers.record({ ...result(), matchStats: { ...stats, misses: 8 } })).code, "RESULT_CONFLICT");
});

test("concurrent different rounds do not lose totals", async () => {
  const f = fixture();
  const replies = await Promise.all(["a", "b", "c"].map(id => f.handlers.record(result(id.repeat(32)))));
  assert.ok(replies.every(reply => reply.ok));
  assert.equal(f.rows.get(`Players:${sub}`).matchWins, 3);
  assert.equal(f.rows.get(`Players:${sub}`).scoredElims, 12);
});

test("concurrent copies of one round count once", async () => {
  const f = fixture();
  const replies = await Promise.all([1, 2, 3].map(() => f.handlers.record(result())));
  assert.ok(replies.every(reply => reply.ok));
  assert.equal(f.rows.get(`Players:${sub}`).matchWins, 1);
});

test("leaderboard uses saved totals and only the authenticated account", async () => {
  const f = fixture();
  await f.handlers.record(result());
  assert.ok((await f.handlers.leaderboard({ accessToken: token(), playerIds: ["Other"] })).ok);
  assert.ok((await f.handlers.leaderboard({ accessToken: token() })).ok);
  assert.equal(f.rows.get(`LeaderBoard:${sub}`).matchWins, 1);
  assert.equal(f.rows.size, 3);
});
