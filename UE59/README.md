# Deathless Lands 5.9 server standings

This folder contains the standings feature for the UE 5.9 project. The parent branch tracks an older 5.8 project. Keep the 5.9 sources separate from that build.

The current working game already contains the feature. To apply it to a compatible 5.9 checkout made before the leaderboard change, copy the contents of this folder's Source directory into the matching game Source directory. From the project root run git apply --check on leaderboard-hooks.patch, then git apply with the same path if the check passes. The hooks assume the 5.9 save subsystem, player naming, UI, online subsystem and game mode. Rebuild the editor and game targets.

Press Y or open Leaderboards from the pause menu. The host tracks the top 100 runs by level, then XP. Runs survive logout and keep their last result on death. The client receives display fields only. An offline account appears as Guest.

The optional -DLLeaderboardExport flag also writes Saved/Leaderboards/leaderboard.json. Review all public display names before publishing a snapshot. The companion website's publish_leaderboard.py validates that file. Keep the private save folder outside the web root and version control. The game has no repository credentials and never pushes data to the site.
