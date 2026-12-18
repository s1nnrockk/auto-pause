# Auto Pause

Geometry Dash mod for Geode 6.1.0 and Geometry Dash 2.2091.

- Adds an AUTO PAUSE button to the in-game pause menu.
- Enable or disable automatic pausing.
- Configure multiple target percentages in one field, separated by commas (example: 25, 50, 75, 90).
- Settings are saved between launches.
- Each configured percentage triggers once per attempt.

Build with CMake and the Geode SDK. Set GEODE_SDK to your local SDK path.

- Checks the latest GitHub Release when the main menu opens.
- Offers an in-game update when a newer version is published.
- Downloads and validates the `.geode` package, keeps a backup of the current package, and asks to restart Geometry Dash to finish installing.
- Every successful Windows GitHub Actions build is published as a GitHub Release.

The updater uses the public latest-release assets `version.txt` and `Auto-Pause.geode`.
