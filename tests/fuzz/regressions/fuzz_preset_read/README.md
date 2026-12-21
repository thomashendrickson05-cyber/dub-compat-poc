# Regression inputs for `fuzz_preset_read`

Every input that ever crashed `fuzz_preset_read` (or tripped a sanitizer) is fixed and its
file is added here. `fuzz_replay_preset_read` replays this directory in every build.
No crash had been found at the time this directory was created, so it holds
only this file. Fuzz targets must accept arbitrary bytes, so this README is
itself replayed as a (harmless) input; that is intended, and it also keeps the
directory tracked by git.
