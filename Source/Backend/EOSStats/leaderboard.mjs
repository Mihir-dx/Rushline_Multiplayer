import { CognitoIdentityProviderClient } from "@aws-sdk/client-cognito-identity-provider";
import { DynamoDBClient } from "@aws-sdk/client-dynamodb";
import { createHandlers } from "./shared.mjs";

const region = process.env.REGION || process.env.AWS_REGION;
export const handler = createHandlers({
  cognito: new CognitoIdentityProviderClient({ region }),
  dynamo: new DynamoDBClient({ region }),
  region, poolId: process.env.USER_POOL_ID, clientId: process.env.CLIENT_ID
}).leaderboard;
