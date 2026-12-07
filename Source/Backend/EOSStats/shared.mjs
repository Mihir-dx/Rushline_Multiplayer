import { createHash } from "node:crypto";
import { GetUserCommand } from "@aws-sdk/client-cognito-identity-provider";
import { GetItemCommand, PutItemCommand, TransactWriteItemsCommand } from "@aws-sdk/client-dynamodb";
import { marshall, unmarshall } from "@aws-sdk/util-dynamodb";

const fields = ["scoredElims", "defeats", "hits", "misses", "headShotElims", "highestStreak",
  "revengeElims", "dethroneElims", "showstopperElims", "gotFirstBlood", "matchWins", "matchLosses"];

class ResultError extends Error {
  constructor(code, message) { super(message); this.code = code; }
}

function inputBody(event) {
  try { return typeof event.body === "string" ? JSON.parse(event.body) : event; }
  catch { throw new ResultError("INVALID_RESULT", "The result is not valid JSON."); }
}

function normalizedStats(value) {
  if (!value || typeof value !== "object" || Array.isArray(value) ||
      Object.keys(value).some(key => !fields.includes(key)))
    throw new ResultError("INVALID_RESULT", "Unexpected match-stat fields.");
  const stats = {};
  for (const field of fields) {
    const count = value[field];
    if (!Number.isInteger(count) || count < 0 || count > 2147483647)
      throw new ResultError("INVALID_RESULT", "Match stats must be nonnegative whole numbers.");
    stats[field] = count;
  }
  if (stats.matchWins + stats.matchLosses !== 1 || stats.gotFirstBlood > 1 ||
      ["headShotElims", "highestStreak", "revengeElims", "dethroneElims", "showstopperElims"]
        .some(field => stats[field] > stats.scoredElims))
    throw new ResultError("INVALID_RESULT", "The result is not a completed valid round.");
  return stats;
}

export function createHandlers({ cognito, dynamo, poolId, clientId, region }) {
  async function authenticate(input) {
    let claims;
    try {
      const parts = input.accessToken.split(".");
      if (parts.length !== 3) throw new Error();
      claims = JSON.parse(Buffer.from(parts[1], "base64url").toString("utf8"));
    } catch { throw new ResultError("UNAUTHORIZED", "Sign in to save match results."); }
    if (claims.iss !== `https://cognito-idp.${region}.amazonaws.com/${poolId}` ||
        claims.client_id !== clientId || claims.token_use !== "access")
      throw new ResultError("UNAUTHORIZED", "Use your Rushline session to save results.");
    // The claims above select the expected pool/client. GetUser verifies the
    // access token's signature, expiry and session and supplies the account.
    let user;
    try { user = await cognito.send(new GetUserCommand({ AccessToken: input.accessToken })); }
    catch (error) {
      if (["NotAuthorizedException", "UserNotFoundException"].includes(error.name))
        throw new ResultError("UNAUTHORIZED", "Your session expired. Sign in again.");
      throw error;
    }
    const attrs = Object.fromEntries(user.UserAttributes.map(attr => [attr.Name, attr.Value]));
    if (!attrs.sub || attrs.sub !== claims.sub || !user.Username)
      throw new ResultError("UNAUTHORIZED", "The account could not be verified.");
    if (input.username && input.username !== user.Username)
      throw new ResultError("ACCOUNT_MISMATCH", "A result can only be submitted for your own account.");
    return { sub: attrs.sub, username: user.Username, email: attrs.email };
  }

  async function read(table, key) {
    const result = await dynamo.send(new GetItemCommand({
      TableName: table, Key: marshall({ databaseid: key }), ConsistentRead: true
    }));
    return result.Item ? unmarshall(result.Item) : null;
  }

  function failure(error) {
    if (!(error instanceof ResultError)) console.error("Rushline result operation failed", error.name);
    return { ok: false, code: error.code || "RETRY", errorMessage: error.message && error instanceof ResultError
      ? error.message : "The save service is unavailable. Please retry." };
  }

  async function record(event) {
    try {
      const input = inputBody(event);
      const account = await authenticate(input);
      if (typeof input.matchId !== "string" || !/^(?:[a-f0-9]{32}|[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12})$/i.test(input.matchId))
        throw new ResultError("INVALID_RESULT", "A completed round needs a valid match ID.");
      const matchId = input.matchId.replaceAll("-", "").toLowerCase();
      const stats = normalizedStats(input.matchStats);
      const hash = createHash("sha256").update(JSON.stringify(stats)).digest("hex");
      const receiptKey = `MATCH#${account.sub}#${matchId}`;
      for (let attempt = 0; attempt < 4; attempt++) {
        const [receipt, existing] = await Promise.all([read("Players", receiptKey), read("Players", account.sub)]);
        if (receipt) {
          if (receipt.resultHash !== hash)
            throw new ResultError("RESULT_CONFLICT", "This round already has a different finalized result.");
          return { ok: true, matchId, duplicate: true };
        }
        const revision = existing?.statsRevision || 0;
        if (!Number.isSafeInteger(revision) || revision < 0)
          throw new ResultError("INVALID_RESULT", "The saved career revision is invalid.");
        const player = { ...existing, databaseid: account.sub, username: account.username,
          statsRevision: revision + 1 };
        if (!player.email && account.email) player.email = account.email;
        for (const field of fields) {
          const previous = existing?.[field] || 0;
          player[field] = field === "highestStreak" ? Math.max(previous, stats[field]) : previous + stats[field];
          if (!Number.isSafeInteger(player[field]) || player[field] > 2147483647)
            throw new ResultError("INVALID_RESULT", "Career totals exceed the supported range.");
        }
        try {
          await dynamo.send(new TransactWriteItemsCommand({ TransactItems: [
            { Put: { TableName: "Players", Item: marshall({ databaseid: receiptKey,
              itemType: "MatchReceipt", accountId: account.sub, matchId, resultHash: hash,
              matchStats: stats, savedAt: new Date().toISOString() }), ConditionExpression: "attribute_not_exists(databaseid)" } },
            { Put: { TableName: "Players", Item: marshall(player),
              ConditionExpression: "attribute_not_exists(statsRevision) OR statsRevision = :revision",
              ExpressionAttributeValues: marshall({ ":revision": revision }) } }
          ] }));
          return { ok: true, matchId, duplicate: false };
        } catch (error) {
          if (error.name !== "TransactionCanceledException") throw error;
        }
      }
      throw new ResultError("RETRY", "Another result is saving. Please retry.");
    } catch (error) { return failure(error); }
  }

  async function leaderboard(event) {
    try {
      const input = inputBody(event);
      const account = await authenticate(input);
      const player = await read("Players", account.sub);
      if (!player?.statsRevision)
        throw new ResultError("INVALID_RESULT", "Save a completed round before updating the leaderboard.");
      try {
        await dynamo.send(new PutItemCommand({ TableName: "LeaderBoard",
          Item: marshall({ databaseid: account.sub, username: account.username,
            matchWins: player.matchWins || 0, statsRevision: player.statsRevision }),
          ConditionExpression: "attribute_not_exists(statsRevision) OR statsRevision <= :revision",
          ExpressionAttributeValues: marshall({ ":revision": player.statsRevision }) }));
      } catch (error) {
        if (error.name !== "ConditionalCheckFailedException") throw error;
      }
      return { ok: true, username: account.username };
    } catch (error) { return failure(error); }
  }
  return { record, leaderboard };
}
