# t8gui

A self-hosted, browser-based GUI for [t8code](https://github.com/DLR-AMR/t8code): load meshes, inspect
cmeshes and forests in a ParaView-like pipeline, create and adapt forests, color and select elements.

`t8gui` is an application you run yourself, not a website: a small C++ server serves the UI on
`localhost` and starts the t8code compute worker with the number of MPI processes you choose in the browser.

> Status: under construction.

## Architecture

```
browser (Svelte + three.js)  ──HTTP/SSE──▶  t8gui (C++ server)  ──TCP──▶  mpirun -n N t8gui-worker (t8code)
```

## License

GPL-2.0-or-later, like t8code. See [LICENSE](LICENSE).
