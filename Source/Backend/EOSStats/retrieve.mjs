import { DynamoDBClient, paginateScan } from "@aws-sdk/client-dynamodb";
import { unmarshall } from "@aws-sdk/util-dynamodb";

const client = new DynamoDBClient({ region: process.env.REGION || process.env.AWS_REGION });
export const handler = async () => {
  try {
    const rows = [];
    for await (const page of paginateScan({ client }, { TableName: "LeaderBoard", ConsistentRead: true })) {
      for (const item of page.Items || []) {
        const row = unmarshall(item);
        if (typeof row.username === "string" && Number.isInteger(row.matchWins) && row.matchWins >= 0) rows.push(row);
      }
    }
    rows.sort((a, b) => b.matchWins - a.matchWins || a.username.localeCompare(b.username));
    return { Leaderboard: rows.slice(0, 10) };
  } catch (error) {
    console.error("Leaderboard read failed", error.name);
    return { errorMessage: "The leaderboard is unavailable. Please retry." };
  }
};
