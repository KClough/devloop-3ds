# Protocol

TCP port 5050, one request per connection. Numbers are little-endian, 32 bits unless noted. Nothing is encrypted.

**Request:** the pairing code (32 bytes, without dashes, padded with zeros), the command (1 byte), 3 zero bytes, the path's length, the data's size, the path, the data.

**Answer:** status, size, then that many bytes. With a wrong pairing code the connection closes without an answer.

| Command | Does | Data in the answer |
|---|---|---|
| `P` | Is it there? | Start time (64 bits, changes with every start), Wi-Fi strength 0-3 |
| `W` | Writes the file | |
| `R` | Reads the file | The file |
| `D` | Deletes the file | |
| `X` | Starts the program and leaves the receiver | |
| `I` | Installs the CIA at the path | Result code, failed step (0: none), title ID (64 bits), version, size, whether a version was installed before, 0 |

Status: 0 good, 1 path not allowed, 2 card error, 3 no such file, 4 no homebrew loader, 5 unknown command.

Paths start with `/3ds/` or `/cias/`; `X` only takes `/3ds/`, `I` only `/cias/`. A file is written under the name `<path>.part` first and replaces the old one once it's whole.

Install steps: 1 can't read the CIA, 2 not a good CIA, 3 unique ID not allowed, 4 can't start, 5 broke off, 6 can't finish, 7 the title isn't there afterwards.
