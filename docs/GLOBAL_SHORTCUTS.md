# Global keyboard shortcuts

Use one shortcut to check your feeds from any application and press it
again to get back to work. Your desktop handles the key combination, so
you can choose any available keys. No shortcuts are assigned by default.

[Windows](#windows) · [macOS](#macos) · [GNOME](#gnome) · [KDE Plasma](#kde-plasma) · [Xfce](#xfce)

## Choose a command

| Option | What happens |
| --- | --- |
| `--toggle` | Launch the reader, restore it, or bring it forward. If the main window already has focus, hide it. |
| `--show` | Launch the reader or bring its window forward. |
| `--hide` | Hide the reader in the system tray, or minimize it if the tray is unavailable. Do nothing if the reader is closed. |
| `--update-all` | Refresh all enabled feeds without bringing an existing window forward. If the reader is closed, start it and refresh. |
| `--exit` | Quit the running reader. Do nothing if it is closed. |

The examples use **Ctrl+Alt+R** for `--toggle`. For a second shortcut,
repeat the steps with `--update-all` and **Ctrl+Alt+U**, or choose another
unused combination.

## Windows

1. Right-click the desktop and choose **New → Shortcut**.
2. Enter the following location. Adjust the path to match your installation
   and keep the option outside the quotation marks.

   ```text
   "C:\Program Files\NotQuiteRSS\notquiterss.exe" --toggle
   ```

3. Click **Next**, name the shortcut **Toggle NotQuiteRSS**, and click **Finish**.
4. Right-click the shortcut and open **Properties → Shortcut**.
5. Click **Shortcut key**, press **Ctrl+Alt+R**, and click **OK**.

Keep the shortcut on the desktop or in the Start menu so Windows can
recognize the key combination.

## macOS

1. Open **Shortcuts**, create a shortcut and name it **Toggle NotQuiteRSS**.
2. Add the **Run Shell Script** action. If necessary, enable **Shortcuts →
   Settings → Advanced → Allow Running Scripts**.
3. Paste this command. Adjust the path if you installed the app elsewhere.

   ```sh
   /Applications/NotQuiteRSS.app/Contents/MacOS/notquiterss --toggle </dev/null >/dev/null 2>&1 &
   ```

4. Open **Details**, click **Add Keyboard Shortcut**, and press
   **Control+Option+R**.

The command runs in the background so the shortcut can finish even when
it starts a new instance of the reader.

## Linux

Use `notquiterss --toggle` if your desktop can find the executable.
Otherwise, use its full path, such as `/usr/local/bin/notquiterss --toggle`.

For an AppImage, make it executable and use its actual path and filename.
For example, if you renamed it to `NotQuiteRSS.AppImage`:

```sh
/home/alex/Applications/NotQuiteRSS.AppImage --toggle
```

On Linux, the AppImage and installed builds forward commands to the running
reader that uses the same data directory. If you set `XDG_DATA_HOME`, use
the same value in your shortcut. Quit older versions before starting the
updated reader for the first time, as they identify instances differently.

### GNOME

1. Open **Settings → Keyboard → View and Customize Shortcuts**.
2. Choose **Custom Shortcuts** and click **+**.
3. Enter **Toggle NotQuiteRSS** for the name and `notquiterss --toggle`
   for the command.
4. Click **Set Shortcut**, press **Ctrl+Alt+R**, and click **Add**.

### KDE Plasma

1. Open **System Settings → Keyboard → Shortcuts**.
2. Select **Add New → Command or Script**.
3. Enter `notquiterss --toggle` and assign **Ctrl+Alt+R**.
4. Click **Apply**.

### Xfce

1. Open **Settings → Keyboard → Application Shortcuts**.
2. Click **Add**, enter `notquiterss --toggle`, and click **OK**.
3. Press **Ctrl+Alt+R** when prompted.

## Things to know

- If a modal dialog is open, `--toggle` and `--show` bring the dialog
  forward. `--hide` leaves it open.
- Hiding to the tray honors your tray preferences, including any settings
  to mark articles read or clear their new status.
- If the window appears but does not take focus, your desktop may be
  restricting window activation. This can happen on Wayland.

See [command-line options and troubleshooting](LOGGING.md) for more details.
