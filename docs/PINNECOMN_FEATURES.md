# Pinnecomn feature notes

This branch is an additive development fork of PineconeMC. The repository description and repository-level metadata are intentionally left unchanged.

## Linked mod lists

- Open **File → Synchronized mod lists…** and link two or more instances.
- New \`.jar\` files are detected in linked \`mods\` folders and copied to the other members of the group.
- File copies use SHA-256 verification and an atomic destination write.
- A recently-created JAR is allowed to settle before it is copied, so a downloader is less likely to distribute a partial file.
- A destination with different content is treated as a conflict. An update is only allowed when the destination still contains the previous version known to the sync service.
- Sync groups are stored in the launcher's local settings. No cloud account or remote sync server is involved.

Current scope: deleting a mod in one instance does not delete it from the other instances. Mod sync is limited to JAR files in the instance's \`mods\` directory; configs, resource packs, shader packs, worlds, and other folders are not synchronized.

## Local download proxy

- Open **File → Local download proxy…**.
- Configure an upstream SOCKS5 server, then start the local relay.
- The relay binds to \`127.0.0.1\` only and the launcher routes Modrinth, CurseForge, and their CDN hostnames through that relay.
- All other launcher traffic keeps the proxy route that was active before the relay was enabled.
- Upstream SOCKS5 username/password authentication is supported. Passwords are deliberately not persisted in the launcher settings file; authenticated upstreams must be started manually after each application restart.

A reachable upstream SOCKS5 endpoint is required. Starting a local listener alone cannot change the network route from the user's ISP. The feature does not bypass provider authentication, API limits, or access restrictions.

## UI treatment

The feature dialogs and main launcher window use the active Qt palette with rounded inputs, buttons, menus, and toolbar controls. The main window fades in on first show, and feature dialogs use a shorter fade-in transition. Colors remain palette-driven so the selected light or dark theme continues to control the interface.


## Provider credentials for derivative builds

The fork does not ship the Microsoft, Ely.by, or CurseForge application credentials inherited from upstream. Register and configure your own credentials where you want those login or provider features enabled. For CurseForge, pass your own key at configure time, for example:

\`-DLauncher_CURSEFORGE_API_KEY=YOUR_OWN_KEY\`

An empty key intentionally disables CurseForge API integration; the local proxy cannot replace the provider's API authorization requirements.


The implementation is event-driven from `ResourceDownloadTask::downloadSucceeded()`; there is no filesystem watcher for the mods folders.


## Windows build

The \`.github/workflows/pinnecomn-windows.yml\` workflow builds the x64 MSVC Release configuration and uploads three GitHub Actions artifacts: the standard install package, the portable package, and the installer. It runs on pushes to \`feature/sync-proxy-modern-ui\` that modify launcher/build sources.

GitHub Actions must be enabled for the fork. If a push does not create a workflow run, enable Actions in the repository's **Settings → Actions → General**, then push a new commit to the feature branch.
