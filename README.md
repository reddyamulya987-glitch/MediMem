# MediMem – AI-Based Smart Healthcare Data and Memory Management System

An Operating Systems mini project written **100% in C** (with embedded HTML and CSS) demonstrating **Paging (Memory Management)** through a clean healthcare dashboard running locally on Windows.

---

## Project Overview

**MediMem** models how an Operating System manages physical RAM using **Paging**:

- **Physical RAM** is divided into **16 fixed-size frames** (`Frame 0` to `Frame 15`), each **4 KB** (total **64 KB RAM**).
- Each **patient medical record** (vitals + clinical data) is divided into **fixed-size 4 KB pages**:
  `Number of Pages = ceil(Data Size in KB / 4 KB)`
- Pages are allocated into any available physical RAM frames (**non-contiguous memory allocation**).
- A **Page Table** maintains the mapping from every patient's **Logical Page Number** to its **Physical Frame Number** and **Page Status** (`Allocated` / `Deallocated`).
- When a patient is **deleted** or **deallocated**, all of its physical frames are immediately returned to the free pool and the RAM Visualization and Page Table update automatically.
- An interactive **Logical-to-Physical Address Translator** computes:
  - `Logical Address = (Page Number × 4096) + Offset`
  - `Physical Address = (Frame Number × 4096) + Offset`

### Website Pages (Separate Routes)
- **`/dashboard`** — Total patients, total/used/available frames, memory utilization percentage, module navigation, and live C log preview.
- **`/patients`** — Add new patients (ID, Name, Heart Rate, Blood Pressure, SpO2, Body Temperature, Data Size), view all registered patients, and delete records to release RAM frames.
- **`/paging`** — Allocate/deallocate pages per patient, translate logical addresses to physical addresses, and reset demo data.
- **`/memory`** — Colour-coded visual grid of all 16 RAM frames showing occupied (`Frame 0 – Patient 101`) vs. free (`Frame 8 – Free`) frames.
- **`/pagetable`** — Live Page Table showing Patient ID, Patient Name, Page Number, Frame Number, and Page Status.
- **`/code`** — Live C Backend Execution Log + complete `main.c` source code viewer (ideal for showing the running C backend during a viva).
- **`/download`** — Downloads the actual `main.c` file directly from the C server.
- **Pure C Implementation**: No JavaScript, no Python, no PHP, no Java, no Node.js, no database, and no external APIs.

---

## Folder Structure

```text
MediMem/
├── main.c               # Complete C backend, OS Paging simulator & embedded HTML/CSS UI
├── Makefile             # GCC build rules for Windows
├── README.md            # Setup, compilation, run, and viva guide
└── .vscode/
    └── tasks.json       # VS Code build & run tasks (Ctrl+Shift+B)
```

---

## Step 1: Install GCC on Windows

First, check if GCC is already installed by opening **PowerShell** or the **VS Code Terminal** and running:

```powershell
gcc --version
```

If `gcc` is not recognized, install MinGW-w64 GCC using **either** method below:

### Option A: Quick Install with WinGet (Recommended)
Open **PowerShell** and run:

```powershell
winget install BrechtSanders.WinLibs.POSIX.UCRT
```

After installation finishes, **close and reopen VS Code** (so the updated `PATH` loads), then verify:

```powershell
gcc --version
```

### Option B: Install via MSYS2
1. Download and install MSYS2 from https://www.msys2.org/
2. Open the **MSYS2 UCRT64** terminal and run:
   ```bash
   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-make
   ```
3. Add `C:\msys64\ucrt64\bin` to your Windows **System Environment Variables → Path**.
4. Close and reopen VS Code, then verify with `gcc --version`.

---

## Step 2: Open the Project in Visual Studio Code

1. Open **Visual Studio Code**.
2. Click **File → Open Folder...**
3. Select the **`MediMem`** folder.
4. Open the integrated terminal using **Terminal → New Terminal** (or press `` Ctrl + ` ``).

---

## Step 3: Compile and Run MediMem

### Method 1: Direct GCC Command (Simplest)
In the VS Code terminal inside the `MediMem` folder, run:

```powershell
gcc main.c -o medimem.exe -lws2_32
```

Then start the local server:

```powershell
.\medimem.exe
```

> **Note:** `-lws2_32` links the built-in Windows Sockets library (`Winsock2`) so the C program can run a local HTTP server.

### Method 2: Using the `Makefile`
If you have `mingw32-make` (or `make`) installed:

```powershell
mingw32-make
mingw32-make run
```

### Method 3: Using VS Code Build Task
Press **`Ctrl + Shift + B`** in VS Code to run the included **Build MediMem (GCC)** task, then run `.\medimem.exe` in the terminal.

---

## Step 4: Open the Local Website

Once the terminal displays:

```text
==================================================================
  MediMem - Smart Healthcare Data & Memory Management (Paging)
==================================================================
  Local Website : http://localhost:8080
  RAM Setup     : 64 KB total (16 frames x 4 KB per frame)
  Press Ctrl+C in this terminal to stop the server.
==================================================================
```

1. Open your browser (Chrome, Edge, or Firefox) and go to:
   **http://localhost:8080**
2. Use the dashboard to add patients, inspect RAM frames, translate logical addresses, deallocate/delete records, and click **Download C Source Code** to download `main.c`.
3. To stop the server, press **`Ctrl + C`** in the VS Code terminal.

---

## Quick OS Viva Demo Flow

1. **Initial State**: Show the 4 preloaded patients occupying `Frame 0` through `Frame 7` (50% RAM used) and their Page Table mappings.
2. **Deallocate / Delete a Middle Patient**: Delete or deallocate **Patient 102** (`Frames 2, 3, 4`). Show those frames turning **Free** (green) while `Frames 0–1` and `Frames 5–7` stay occupied.
3. **Non-Contiguous Allocation**: Add a new **16 KB (4-page)** patient. Show that Paging automatically places its pages into **non-contiguous** free frames (`Frame 2, Frame 3, Frame 4, Frame 8`) without external fragmentation.
4. **Address Translation**: Use the Logical-to-Physical Address Translator to translate any patient's `(Page, Offset)` into its exact physical RAM address.
5. **RAM Full Handling**: Keep adding patients until free frames run out to demonstrate graceful **RAM Full** error handling.
