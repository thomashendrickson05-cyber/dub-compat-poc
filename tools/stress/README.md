# Stress

`rush.cpp`: several instances at once, each with a new preset every 5 to 400 ms of sound, notes from one sample to a second and a half, up to 40 keys, pedals, wheels. It stops with an error if the audio call takes or gives back memory, if a
sample is not finite, or if anything still sounds after all keys and pedals are up. It is not part of the build or of `ctest`; with a finished build in `B`:

```bash
g++ -O2 -std=c++17 -I include tools/stress/rush.cpp B/src/core/libvcompat_core.a B/libvcompat_upstream.a -lpthread -o rush
./rush FOLDER_WITH_PRESETS tests/fixtures/osc_basic.vital 4 50
```

With the address or thread check: the same flags as the build, and `-DRUSH_NO_COUNT`.
