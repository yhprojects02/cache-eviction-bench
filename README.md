# Cache Eviction Bench

**Cache Eviction Bench** is a zero-dependency **C++20** cache eviction simulator and Miss Ratio Curve (MRC) sizing workbench. Drag-and-drop your own real access traces (`.csv`, `.tsv`, Redis `MONITOR` logs, Nginx access logs, or plain key lists up to 10 MB) to benchmark **LRU**, **O(1) LFU**, **ARC (Adaptive Replacement Cache)**, and **S3-FIFO (SOSP '23)** side-by-side in memory, spot scan-pollution thrashing, find the exact capacity knee point, and export a **Markdown Sizing Brief** or **JSON Telemetry**.

## Live Preview & Architecture

### Desktop Workspace
![Desktop UI](docs/images/ui-desktop.png)

### Mobile Workspace
![Mobile UI](docs/images/ui-mobile.png)

### System Architecture & Eviction Pipeline
![System Logic Flow](docs/images/logic-flow.png)

## Key Capabilities

1. **Real Trace File Upload (Zero Disk Persistence)**: Upload or drag-and-drop `.csv`, `.tsv`, `.log`, or `.txt` traces up to 10 MB via `POST /api/benchmark` (`multipart/form-data`), auto-detecting CSV `key,size_bytes`, Redis `MONITOR`, Nginx Combined Access Logs, or plain key-per-line streams.
2. **4 Production C++20 Eviction Engines**:
   - **LRU**: Doubly-linked recency list + hash map (`O(1)`).
   - **LFU**: Frequency-bucketed `O(1)` eviction with LRU tie-breaking.
   - **ARC**: Self-tuning `T1`/`T2` live lists + `B1`/`B2` ghost lists with adaptive `p`.
   - **S3-FIFO**: Scan-resistant 3-queue FIFO (`10%` Small probation + `90%` Main + Ghost filter) that blocks one-hit-wonder batch scans from flushing hot working sets.
3. **5-Tier Miss Ratio Curve (MRC)**: Sweeps `0.25x`, `0.5x`, `1x`, `2x`, and `4x` of your target slot capacity to pinpoint the RAM knee where hit ratio gains flatten out.
4. **One-Click Sizing Export**: Copy or download **Markdown Sizing Briefs (`.md`)** and **JSON Telemetry (`.json`)**.

## Local Development

```bash
cp .env.example .env
make test
make run
```

Open `http://localhost:8080`.

## Deployment (GHCR + Dokploy / Docker)

Every push to `main` builds a `linux/amd64` Debian Slim C++20 binary image via `.github/workflows/build.yml`:

```bash
docker run -d -p 8080:8080 ghcr.io/yhprojects02/cache-eviction-bench:latest
```

Includes a built-in `GET /api/health` endpoint on port `8080`.
