# pinnecomn — feature notes

This fork keeps the upstream PineconeMC/Prism Launcher description and project identity unchanged. Feature work is developed on a separate branch.

## Mod synchronization

- Linking two instances creates a bidirectional relationship.
- Linked relationships form a transitive group: a mod added to any member is copied to every other member.
- The watcher monitors each instance's mods directory and batches filesystem notifications before reconciling.
- Only .jar and .jar.disabled files are synchronized.
- Files are copied atomically and compared by SHA-256.
- Existing files are never overwritten. If a target already has a file with the same relative path but a different hash, the conflict is logged and left for the user to resolve.
- Deletions are not propagated. Unlinking instances does not remove files already copied.

Use the instance context menu → Mod synchronization to link or unlink another instance.

## Local provider proxy

The Proxy settings page includes an optional local process manager. It starts a user-installed sing-box executable using:

    sing-box run -c <config-file>

The configured sing-box inbound must listen on 127.0.0.1 using SOCKS5 on the port selected in the launcher (default 20808). Configure a working remote outbound/upstream in the sing-box config yourself; the launcher does not bundle public proxy servers, credentials, or remote endpoints.

When the process is active, only requests to the following provider domains are routed through the local SOCKS5 inbound:

- modrinth.com and modrinth-labs.com
- curseforge.com
- forgecdn.net
- cursecdn.com

Other launcher requests retain the normal proxy selection from Settings → Proxy. This avoids routing Microsoft authentication and ordinary Minecraft downloads through the provider proxy.

The process manager checks that the local port accepts TCP connections before enabling routing. This confirms that the inbound is listening, not that the configured upstream is reachable or that a third-party provider will be accessible from every network. A provider may add or change CDN domains; update the allowlist only after confirming the actual request hosts.

## UI polish

The main window applies a palette-aware control style with consistent spacing, rounded menus and controls, stronger focus states, and a short eased fade when the selected instance changes. Existing theme selection remains available.

## Build and verification

The changes are integrated into launcher/CMakeLists.txt. A full build and runtime test still need to be run by CI or a local Qt 6/CMake build environment.