# RdDragon

A RenderDragon shader loader for **MCPelauncher on Linux x86_64**. Import a local shader pack, choose a variant, and switch shaders from the in-game **Mods** menu. RdDragon updates **Global Resources** for the selected profile while keeping your other resource packs in their existing order.

[Install](#install)

![Sunlight streaming through the trees above a misty valley in Minecraft Bedrock](docs/images/GIF2.webp)

## Install

1. Download `libRdDragon.so` from [Releases](https://github.com/pk9cx/RdDragon/releases).
2. Close Minecraft and copy `libRdDragon.so` into the `mods/` folder. Create it if it doesn't exist.
3. Launch Minecraft and open **Mods → RdDragon**.

### Native / AppImage

```text
~/.local/share/mcpelauncher/mods/libRdDragon.so
```

### Flatpak

```text
~/.var/app/io.mrarm.mcpelauncher/data/mcpelauncher/mods/libRdDragon.so
```

## Switch shaders

Save and exit your world before switching packs.

1. Open **Mods → RdDragon** and select **Import RD**.
2. Choose a local `.mcpack` with RenderDragon materials for Android.
3. Select the pack under **Installed Shaders** and choose a variant if the pack offers one.
4. Let Minecraft restart. If it stays open, close the game and launch it again with the same profile.

<p align="center">
  <img src="docs/images/menu.webp" width="380" alt="RdDragon menu with Newb X Stars Reimagined marked Active and the Import RD button below the shader list">
</p>

To switch back to a pack you already imported, select it from the list. The **Active** label shows which pack is in use.

- **Disable on next launch** starts the next session without a shader.
- **Undo last change** restores the previous selection.

## Build from source

**Requirements:** CMake, Ninja and [Android NDK r27d](https://github.com/android/ndk/wiki/Unsupported-Downloads).

```bash
export ANDROID_NDK_HOME="$HOME/android-ndk-r27d"

cmake -S . -B build -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=x86_64 \
  -DANDROID_PLATFORM=android-24 \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5

cmake --build build -j$(nproc)

"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" build/libRdDragon.so
```

**Output:** `build/libRdDragon.so`

**SHA-256:** `2b01d06a54fda185bb54fbd1035985d2e89577998fa9b0f1366e3d92683970c5`


project created with the aid of AI
