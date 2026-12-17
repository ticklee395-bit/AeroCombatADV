# Build AeroCombat ADV online (no PlatformIO install on your PC)

This project includes a GitHub Actions workflow. GitHub's hosted runner installs PlatformIO and tries to compile the project for the `cardputer-adv` environment.

## Steps

1. Sign in to https://github.com/ (create a free account if needed).
2. Create a new repository at https://github.com/new. Give it a name such as `AeroCombatADV`. Public or private is fine; GitHub Actions availability and usage limits depend on your account/repository.
3. Extract this ZIP on your computer.
4. Open the new repository page. Choose **Add file → Upload files**. Upload the project files and folders from the extracted directory: `platformio.ini`, `src/`, `include/`, `README.md`, `BUILD_STATUS.txt`, and `.gitignore`. Commit the upload.
5. Add the workflow file using GitHub's web editor: **Add file → Create new file**. In the filename box, type exactly `.github/workflows/build.yml`.
6. Copy the contents of the included `.github/workflows/build.yml` into the editor and commit it to the default branch.
7. Open the repository's **Actions** tab. Select **Build AeroCombat ADV**. A run should start after the commits; if not, use **Run workflow**.
8. Open the completed run. If it is green, scroll to **Artifacts** and download `AeroCombatADV-firmware`. Extract that downloaded ZIP; it should contain `firmware.bin`.

## Important

- A red/failed run means the compiler found a build problem. Open the failed run and copy the first actual compiler error from the log; do not install a failed or missing binary.
- A green build confirms compilation only. It does not prove that the game works on the physical Cardputer ADV or that every M5Launcher version accepts this image. Hardware testing is still required.
- The build workflow is for compiling only. It does not flash your device or write to your SD card.
