# Windows packaging

Run `python scripts/build-windows-installer.py` from the repository root with
Inno Setup 6.4 or newer after the x64 deployment and signature checks in
[Windows CI](../../.github/workflows/windows.yml). Use `--iscc` for a custom
compiler path. The installer goes in `_build/installer`. The original deployment
directory remains suitable for ZIP distribution.

For unattended setup, pass `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART` and
either `/ALLUSERS` or `/CURRENTUSER /DIR="D:\Apps\NotQuiteRSS"`. The latter
selects portable mode. Do not launch a portable installation as administrator.
Use a dedicated folder and keep all-users installations in Program Files.

The installer records relative paths and SHA-256 hashes in `install.manifest`.
It only retires unchanged files from an earlier valid list. Files that
still ship are replaced, so keep custom themes under distinct names.
A missing or corrupt list disables cleanup for that upgrade. This also
applies to the first upgrade from a manually extracted ZIP. The checksum
detects corruption and does not authenticate a writable directory.

Setup backs up existing payload files temporarily for ordinary cancellation.
After an interruption rerun the same installer before starting the reader.
Setup verifies the new payload before removing obsolete files and replacing
the old list. Exit code 10 indicates a failure in that final step.
Updates are not atomic across power loss. The native uninstall log tracks
installed paths independently, including previously shipped files. Move any
modified copies of supplied files elsewhere before uninstalling.
