# Releasing WSMod

Releases are built by GitHub Actions from a tag, so the published binary always comes from the tagged source
and a passing test run.

## Steps
1. Make sure `main` is green in CI.
2. Set `version` in `meson.build` (e.g. `0.2.0`) and commit it.
   Players' `settings.ini` and `diagnostics.ini` are made anew for the new version (the old ones kept as backups), so
   check that every default the release changes has a `WSModDefaultChange` in its feature's `changed_defaults`, with
   this version: otherwise an older file's old default is kept as if the player had chosen it.
   A feature that has another name since the last release needs its `former_name`, or what players set is lost.
3. Tag and push: `git tag v0.2.0 && git push origin v0.2.0`. The tag **must** equal `v` + the `meson.build`
   version, or the workflow stops before building.
4. The `release` workflow builds, runs the host and Wine tests, runs `scripts/package_release.sh`, and
   publishes a release with two files:
   - `WSMod-<version>-win64.zip`: `version.dll`, `LICENSE`, `THIRD_PARTY_NOTICES.txt`, `README.md`
   - `SHA256SUMS`: SHA-256 of the zip and of the bare `version.dll`
5. Edit the generated release notes if needed, and say which game build it was tested against.

Don't create the release by hand on GitHub: pushing the tag is what starts the workflow, and it creates the
release only once the tests have passed.

To try the packaging locally: `meson compile -C buildDir && scripts/package_release.sh buildDir dist`.

## Verifying a download
```
sha256sum -c SHA256SUMS --ignore-missing     # Linux/macOS
Get-FileHash WSMod-0.2.0-win64.zip -Algorithm SHA256   # Windows PowerShell; compare with SHA256SUMS
```
Building the same tag again with the same compiler gives the same `version.dll` (the link leaves out the
PE timestamp) and the same zip (the zip's timestamps are fixed). A different MinGW GCC version gives
different DLL bytes, so a checksum from your own build matches the published one only with the compiler the
release used (the GCC in the GitHub runner's `gcc-mingw-w64-x86-64` package).

## Antivirus false positives
`version.dll` is a proxy DLL that hooks the game's entry point. Heuristic scanners often flag that pattern
even though the code is open. If a scanner flags a release: confirm the checksum, build from the tagged
source yourself, and if you wish report the false positive to the vendor with the checksum. Do not ask
users to disable their antivirus; tell them to build from source or add an exclusion for the game folder.

## Not done yet
Releases are not code-signed (no certificate), which also contributes to false positives.
