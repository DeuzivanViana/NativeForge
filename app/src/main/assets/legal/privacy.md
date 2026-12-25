# Privacy

NativeForge has no ads, analytics, trackers or accounts. Its author receives nothing about you or your projects, and there is no NativeForge server.

## What stays on your phone

Projects, settings, signing keys and crash reports are kept in the app's private storage, or in the folders you choose for your projects. Saved signing passwords and git tokens are encrypted with a key of the device's keystore. Android's backup does not copy the app's data. Uninstalling the app deletes everything in its private storage.

A crash report leaves the phone only when you share it yourself, with the app you pick.

## When the app uses the network

- Package downloads: when you install the compiler or a library, or refresh the package lists, the app connects to Termux's package servers (packages-cf.termux.dev and packages.termux.dev) and to the package repositories you added in Settings. Like any web server, they see your IP address and which files are requested, and the app names itself and its version.
- Git: cloning, fetching, pulling and pushing connect to the server in the address you give, with the user name and token you enter for it.
- Remote access: while you have it on, the phone answers browsers on your local network that you paired with a code. Nothing passes through another server.
- Your programs: programs you write or run, and commands in the terminal, can use the network on their own.

These servers have their own privacy policies.

## Permissions

- Files: to open and create projects in folders outside the app. The app reads only the folders you open.
- Install packages: to install an app you exported, after you confirm.
- Notifications, foreground service and battery: to keep builds and remote access running.
- Camera, location, Bluetooth, NFC and biometrics: only for programs you run that ask for them, such as some of the examples. NativeForge itself does not use them.

## Apps you export

Apps exported from NativeForge send nothing to NativeForge or its author. What they do with their users' data is up to the person who publishes them, who needs a privacy policy of their own where a store or the law asks for one.

## Changes and contact

The history of this text is public in the source repository. For questions, open an issue at https://github.com/DeuzivanViana/NativeForge/issues
