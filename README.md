# Rushline Multiplayer

Rushline is a multiplayer first-person shooter built with Unreal Engine 5.5. In a private match, one player hosts a listen server and shares a four-digit room code. Friends enter the code to join through Epic Online Services. The AWS backend handles room registration, match statistics, and leaderboard queries.

| Source | What to look for |
| --- | --- |
| [FPSTemplate](Source/FPSTemplate) | Player movement, weapons, recoil, hit feedback, and combat HUD |
| [DedicatedServers](Source/DedicatedServers) | Lobby and match flow, authentication, room-code lifecycle, and player statistics |
| [LobbyUIEditor](Source/LobbyUIEditor) | Unreal Editor tooling for Widget Blueprints and gameplay verification |
| [EOSRooms](Source/Backend/EOSRooms) | AWS Lambda handlers for room codes and EOS identity verification |
| [EOSStats](Source/Backend/EOSStats) | Match-result validation, DynamoDB storage, and leaderboard queries |

## Running the backend tests

With Node.js 22 and npm installed, run the following commands from the repository root.

```sh
cd Source/Backend/EOSRooms
npm ci
npm test
cd ../EOSStats
npm ci
npm test
```

## Unreal project dependencies

This repository contains the C++ modules, Unreal target rules, and backend source. Running the game requires the project content, Widget Blueprints, plugins, and service configuration from the full Unreal project.

The game uses SuperGrid from Fab for environment design, weapons and animations from Epic Games’ Lyra sample, and Epic Games’ UE5 mannequin. Those assets are distributed separately by their publishers.
