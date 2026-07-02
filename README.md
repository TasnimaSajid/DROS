# DROS — Disaster Response Optimization System

DROS is a C++/SFML decision-support simulation that helps emergency management authorities **prioritize disasters, allocate resources, compute optimal response routes, and manage road connectivity** in disaster-prone regions. It was built as a practical, DSA-focused application of priority queues, graphs, and shortest-path/greedy algorithms.

> The system is inspired by real disaster incidents in the northern areas of Pakistan (Swat, Khyber Pakhtunkhwa, and Gilgit-Baltistan), where delayed response, poor prioritization, blocked roads, and inefficient resource allocation repeatedly worsened outcomes. Full write-up: [`docs/Project Report.docx`](docs/Project%20Report.docx).

## Problem Statement

During major disasters in northern Pakistan, emergency response often suffers from:
- Multiple simultaneous disaster reports with no structured priority mechanism
- Limited emergency resources and no systematic way to assign them
- Road blockages (landslides, floods) that invalidate static routes
- Manual, delayed decision-making

DROS addresses this by automatically prioritizing incoming disasters, dynamically computing optimal routes, allocating the best available resource, and adapting in real time to changing road conditions.

## Architecture

The application follows a strict **backend/frontend separation**: all computation (priority queue, graph, Dijkstra, greedy allocation) lives in the `Backend` namespace, and the SFML frontend only renders state and captures input — it performs no decision logic itself.

## Core Data Structures & Algorithms

| Concept | Used for | Why |
|---|---|---|
| **Priority Queue (max-heap)** | Disaster triage | Guarantees the most critical disaster (by `severity * 1000 + urgency`) is always served first — severity dominates urgency so a highly severe disaster is never skipped for a merely urgent one |
| **Graph (adjacency list)**, weighted & undirected | Road network of 16 locations across Swat, the Karakoram Highway, and Gilgit-Baltistan | Memory-efficient and fast for sparse road networks; edges carry travel time in minutes |
| **Dijkstra's algorithm** | Shortest-time route from a resource base to a disaster site | All edge weights are non-negative, guarantees the optimal ETA and full path |
| **Greedy allocation** | Resource dispatch | For a given disaster, computes Dijkstra ETA from every available resource and dispatches whichever has the minimum ETA |
| **Dynamic graph updates** | Road control | Blocking/unblocking a road removes/restores its edge and the adjacency list is rebuilt, so all subsequent routing automatically adapts — no extra logic needed |

### Priority scoring

```cpp
int score() const { return severity * 1000 + urgency; }
```
Severity (1–10) is multiplied by 1000 so it always dominates urgency (1–100): e.g. a severity‑9/urgency‑10 disaster (score 9010) is correctly prioritized over a severity‑5/urgency‑90 disaster (score 5090) — a simple additive score would get this backwards.

### Road network

The graph models 16 real-inspired locations (e.g. Mingora, Bahrain, Kalam, Besham, Dasu, Chilas, Gilgit, Hunza, Sost) connected by weighted, bidirectional edges representing travel time. See `Backend::buildNorthernAreasGraph()` in [`src/DROS.cpp`](src/DROS.cpp).

<p align="center">
  <img src="assets/screenshots/road-network-graph-diagram.png" alt="DROS road network graph" width="520">
</p>

*Live in-app Graph View — edge labels are travel time in minutes. Blocked roads (via Road Control) disappear from this view automatically.*

<details>
<summary>Reference diagram (generated from the same edge data, region-colored)</summary>

<p align="center">
  <img src="assets/screenshots/road-network-graph-diagram.png" alt="DROS road network reference diagram" width="480">
</p>

Colors group nodes by region — Swat belt, KKH gateway corridor, and Gilgit-Baltistan — generated directly from the edge list in `buildNorthernAreasGraph()` for a clearer, less cluttered read of the same network.
</details>

## Application Flow

1. **Title Screen** — intro screen, no backend interaction.
2. **Main Menu** — Start System / About / Exit. Starting initializes the graph, seeds resources, and starts the disaster feed.
3. **Dashboard** — a sidebar with five live views, each backed directly by `Backend` functions:
   - **Alerts** — top-K disasters by priority (`getTopKDisastersString`), auto-updating as new disasters arrive
   - **Graph View** — visual road network; blocked roads disappear automatically
   - **Resources** — available emergency resources and base locations (`getResourcesString`)
   - **Dispatch Plan** — combines the priority queue + Dijkstra + greedy allocation to show the selected disaster, selected resource, ETA, and route (`getDispatchPlanString`)
   - **Road Control** — toggle roads blocked/unblocked, which directly and immediately affects route computation (`getRoadControlString`)

## Screenshots

| Main Menu | About |
|---|---|
| ![Main menu](assets/screenshots/main-menu.png) | ![About screen](assets/screenshots/about-screen.png) |

**Dispatch Plan** — priority queue + Dijkstra + greedy allocation combined into one view:

<p align="center">
  <img src="assets/screenshots/dispatch-plan.png" alt="Dispatch plan view" width="600">
</p>

More screenshots and a full UI walkthrough are available in [`docs/Project Report.docx`](docs/Project%20Report.docx).

## Project Structure
```
DROS/
├── src/
│   └── DROS.cpp              # Backend (DSA/algorithms) + SFML frontend
├── assets/
│   └── fonts/                # UI fonts (Arial, Fredoka SemiExpanded)
├── docs/
│   └── Project Report.docx   # Full academic write-up: design rationale, diagrams, code walkthrough
└── .vscode/                  # Editor config (Windows/MSYS2 build setup)
```

## Requirements
- C++17 compiler (developed with MinGW-w64 / MSYS2 g++)
- [SFML 2.x](https://www.sfml-dev.org/) — graphics, window, system, audio, network modules

## Building & Running

Install SFML 2.x for your compiler (MSYS2 example):
```bash
pacman -S mingw-w64-x86_64-sfml
```

Compile and run:
```bash
g++ src/DROS.cpp -o DROS -lsfml-graphics -lsfml-window -lsfml-system -lsfml-audio -lsfml-network -std=gnu++17
./DROS
```

Make sure the SFML runtime DLLs are on your PATH (or alongside the built executable) and that `assets/fonts/` is available relative to the working directory.

## Scope

This project focuses on algorithmic decision-making and simulation as a practical, educational application of DSA — it intentionally does **not** include live GPS data, real government databases, or real-time communication systems.

## Documentation

For full design rationale, architecture diagrams, code snippets, and screenshots of the GUI, see [`docs/Project Report.docx`](docs/Project%20Report.docx).

## License

Add a license of your choice (e.g. MIT) if you intend for others to reuse this code.
