# Connect Four Linux Kernel Module

**Author:** Satya Thakur  
**License:** GPL  
**Device File:** `/dev/fourinarow`  

A Linux character device driver implementing the classic **Connect Four** game (8x8 board) against a kernel-level AI opponent.

---

## 🎮 Features

- **Character Device Interface:** Full gameplay conducted via standard Linux character device `/dev/fourinarow`.
- **Automatic Permissions:** Automatically configured with `0666` mode (read/write access for non-root users).
- **Turn-based PvE Gameplay:** Supports player as Yellow (`Y`) or Red (`R`) against the computer. Yellow always moves first.
- **Rules & Win Detection:** Full 4-in-a-row detection across rows, columns, diagonals, and anti-diagonals, plus tie detection when the board fills.
- **Thread Safe:** Strict mutex synchronization protecting kernel game state from race conditions during concurrent reads/writes.
- **Modern Kernel Compatibility:** Fully compatible with modern Linux kernels (6.4+) as well as earlier releases.

---

## 🕹️ Command Reference

Interact with `/dev/fourinarow` by writing commands (`echo`) and reading responses (`cat`).

| Command | Arguments | Description | Responses |
| :--- | :--- | :--- | :--- |
| `RESET` | `Y` or `R` | Starts a new game. Sets player's color (`Y` = Yellow, `R` = Red). Note: Yellow (`Y`) always moves first. | `OK\n`, `INVALID\n` |
| `DROPC` | `A`-`H` (or `a`-`h`) | Drops the player's chip into the specified column (A through H). | `OK\n`, `WIN\n`, `TIE\n`, `FULL\n`, `OOT\n`, `NOGAME\n`, `INVALID\n` |
| `CTURN` | None | Prompts the computer AI to make its move. | `OK\n`, `LOSE\n`, `TIE\n`, `OOT\n`, `NOGAME\n` |
| `BOARD` | None | Outputs the 8x8 ASCII representation of the current board (top to bottom). | 8 lines of 8 characters (`0`, `R`, `Y`) |

### Status Responses:
- `OK`: Move or action succeeded.
- `WIN`: Player has connected four in a row and won the game.
- `LOSE`: Computer connected four in a row; player lost.
- `TIE`: Board is full with no winner.
- `FULL`: Selected column is full.
- `OOT`: Out of turn (e.g., player trying to move during computer's turn or vice versa).
- `NOGAME`: No game in progress. Use `RESET [Y|R]` first.
- `INVALID`: Invalid column letter, color, or syntax.
- `UNKNOWN`: Unrecognized command.

---

## 🔨 Building and Loading

### Prerequisites
Make sure your Linux system has kernel development headers and build tools installed:
```bash
# On Ubuntu / Debian:
sudo apt-get update
sudo apt-get install build-essential linux-headers-$(uname -r)
```

### Build & Run Steps

1. **Navigate to the module directory:**
   ```bash
   cd KernelGame
   ```

2. **Compile the module:**
   ```bash
   make
   ```

3. **Insert the kernel module:**
   ```bash
   sudo insmod fourinarow.ko
   ```

4. **Verify device creation:**
   ```bash
   ls -l /dev/fourinarow
   # Should display: crw-rw-rw- 1 root root ... /dev/fourinarow
   ```

5. **Play a Game:**

   ```bash
   # Start a new game as Yellow (Player goes first)
   echo "RESET Y" > /dev/fourinarow
   cat /dev/fourinarow
   # Returns: OK

   # Drop chip in Column D
   echo "DROPC D" > /dev/fourinarow
   cat /dev/fourinarow
   # Returns: OK

   # Let the computer make a move
   echo "CTURN" > /dev/fourinarow
   cat /dev/fourinarow
   # Returns: OK

   # View the current board
   echo "BOARD" > /dev/fourinarow
   cat /dev/fourinarow
   ```

6. **Unload the module:**
   ```bash
   sudo rmmod fourinarow
   ```

7. **Clean build artifacts:**
   ```bash
   make clean
   ```
