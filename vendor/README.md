# Vendored projects

Third-party checkouts used by the build/deploy tooling.

## `zuneslayer/`

Upstream Zune exploit/nativeapp template, cloned from:

```text
https://github.com/CUB3D/zuneslayer
```

Our changes are applied by `src/tools/prepare_zuneslayer_nativeapp.py`:

- install `src/helper/zune30_nor_tool.cpp` as `nativeapp/main.cpp`
- copy `nor_flash.c/h`
- copy `wifi_exfil.c/h`
- force `IS_ZUNE_80 = false`
- recreate `exploiter/Content/Content.contentproj`

Do not edit the vendored tree by hand when a script can reproduce it.
