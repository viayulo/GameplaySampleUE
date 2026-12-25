# GameplaySample

A collection of reusable **Unreal Engine** C++ gameplay plugins paired with a playable third-person shooting range demo.

## Requirements

- **Unreal Engine 5.9** (C++20)
- Visual Studio / MSVC toolchain compatible with UE 5.9
- **Git LFS** (used for `.uasset` and `.umap` files)

## Quick Start

1. Clone the repository and fetch binary assets:
   ```powershell
   git lfs pull
   ```
2. Build the Development Editor target (replace `<UE_ROOT>` and `<REPO_ROOT>` with your local paths):
   ```powershell
   & "<UE_ROOT>\Engine\Build\BatchFiles\Build.bat" GameplaySampleEditor Win64 Development -Project="<REPO_ROOT>\GameplaySample.uproject" -WaitMutex -FromMsBuild

## License

MIT — see [LICENSE](LICENSE).
