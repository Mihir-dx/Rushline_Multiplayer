import { CognitoIdentityProviderClient } from "@aws-sdk/client-cognito-identity-provider";
import { DynamoDBClient } from "@aws-sdk/client-dynamodb";
import { createRemoteJWKSet } from "jose";
import { createRoomHandler } from "./rooms.mjs";
import { createEOSVerifier } from "./verify-eos.mjs";

const region = process.env.AWS_REGION;
const keys = createRemoteJWKSet(new URL("https://api.epicgames.dev/auth/v1/oauth/jwks"), { timeoutDuration: 5000 });
const verifyEOS = createEOSVerifier(keys, { clientId: process.env.EOS_CLIENT_ID, productId: process.env.EOS_PRODUCT_ID,
  deploymentId: process.env.EOS_DEPLOYMENT_ID, sandboxId: process.env.EOS_SANDBOX_ID });
export const handler = createRoomHandler({ cognito: new CognitoIdentityProviderClient({ region }),
  dynamo: new DynamoDBClient({ region }), verifyEOS, region,
  poolId: process.env.USER_POOL_ID, clientId: process.env.CLIENT_ID, table: process.env.ROOM_TABLE });
