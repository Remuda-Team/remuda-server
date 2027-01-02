# Remuda Server

The server of Remuda, a multiplayer platform for the PC version of Red Dead Redemption.

**State:** early work. Players can connect, get a place and stand in the world. They cannot see each other yet.

## Build

You need Windows, Visual Studio 2022 with C++, CMake 3.25 or later, and Ninja. You also need vcpkg in `../tools/vcpkg`, or its path in `REMUDA_VCPKG`.

```
build.cmd release
```

This builds the server and runs all tests. The first build also builds the libraries.

## Use

1. Start `build\release\bin\remuda-server.exe`. The first start makes the file `settings.xml` next to it.
2. Change the name, the port, the places or the spawn place in `settings.xml`, and restart the server.
3. Open the UDP port in your firewall. The standard port is 30120.

Commands in the server window: `status` shows the players, and `stop` ends the server.

The connection is encrypted, but it does not prove which server answers.

## Folders

| Folder | Content |
|---|---|
| `shared/` | The messages. The client uses the same code |
| `src/` | The server program and its rules |
| `vcpkg-ports/` | The corrected recipe of the network library |
| `tests/` | The tests |
