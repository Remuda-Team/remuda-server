# Remuda Server

The server of Remuda, a multiplayer platform for the PC version of Red Dead Redemption.

**State:** early work. The rules and the messages have tests. The network connection comes next, so there is no program to start yet.

## Build

You need Windows, Visual Studio 2022 with C++, and CMake.

```
build.cmd release
```

This builds the library and runs all tests.

## Folders

| Folder | Content |
|---|---|
| `shared/` | The messages. The client uses the same code |
| `src/` | The rules of the server |
| `tests/` | The tests |
