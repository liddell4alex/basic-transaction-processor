# Basic Transaction Processor

## Author

- **Name:** Alejandro Cons Andablo ([@liddell4alex](https://github.com/liddell4alex))
- **Affiliation:** Universidad Nacional Autónoma de México (UNAM), ENES Unidad Morelia
- **Course:** Sistemas de Bases de Datos Distribuidas
- **Contact:** alexmixsep@gmail.com

## Description

A distributed transaction processor written in C++ on top of MariaDB. A network of independent stores (one database per node) is managed from a terminal menu, and operations that touch more than one node run as **two-phase commit (2PC)** transactions using MariaDB's XA support, so they either happen in every store or in none.

The goal of the project is to put the core ideas of the course into practice: ACID guarantees, locking, rollback and crash recovery in a distributed setting.

## Features

- **Distributed network of stores.** Each store is a separate database (and can live on a different machine). Every store keeps a registry of all the nodes (`store` table).
- **Local data, distributed queries.** A client or a table record lives only in the store where it was created. Searching clients, viewing table records and listing tables query every store in the network.
- **Atomic multi-store operations.**
  - *Transfer a client* between stores with 2PC over XA.
  - *Create a table* in every store, all-or-nothing (compensated with `DROP TABLE`).
  - *Add a store* to the network: validates it, syncs the node registry everywhere and copies the structure of the existing tables.
- **Crash recovery.** A coordinator log decides the outcome of unfinished transactions and the program finishes them on the next start.
- **Safe SQL.** Every query that uses user input is a prepared statement, and table and column names are validated and quoted.

## How it works

### ACID in this project

| Property | How it is enforced |
|---|---|
| **Atomicity** | `START TRANSACTION` / `COMMIT` / `ROLLBACK` inside a store (a client and its address are saved together). `XA START / END / PREPARE / COMMIT / ROLLBACK` across stores. |
| **Consistency** | Primary, unique and foreign keys in every store, identifier validation, and a network-wide check that an RFC is not already registered in another store. |
| **Isolation** | InnoDB row locks with `SELECT ... FOR UPDATE`. Rows are always locked in the same order (client, then address) to avoid deadlocks between concurrent operations. |
| **Durability** | InnoDB, and the coordinator writes its decision to a log with `fsync` **before** telling any store to commit. A prepared XA branch survives a disconnection. |

### Two-phase commit (client transfer)

The program is the **coordinator** and each store is a **participant**. Each store gets its own connection and its own XA branch (the global transaction id plus the store name).
 
1. **Begin.** The coordinator writes `BEGIN` in its log.
2. **Phase 1: prepare.** On both stores it runs `XA START`, does its part of the work, then `XA END` and `XA PREPARE`. A store that is prepared has promised it can commit.
   - The work is: lock the client and address rows in the source store (`FOR UPDATE`), delete them there and insert them in the destination store.
3. **Decision.**
   - If any store failed to prepare, the coordinator logs `ABORT` and runs `XA ROLLBACK` on both. Nothing changes.
   - If both are prepared, the coordinator logs `COMMIT` and flushes it to disk (`fsync`). **This is the moment the transaction is decided**, and it happens before any store is told to commit.
4. **Phase 2: commit.** The coordinator runs `XA COMMIT` on both stores.
5. **End.** The coordinator writes `END` in its log.


### Recovery on startup

If the program dies in the middle of a transfer, the stores are left with *prepared* branches that keep their locks. On every start, before showing the menu, the program:

1. Reads the node registry and runs `XA RECOVER` on every reachable store.
2. For each prepared branch created by this program, looks the transaction up in the log.
3. Runs `XA COMMIT` if the log has a `COMMIT` decision, and `XA ROLLBACK` otherwise (**presumed abort**: no decision means nothing was committed).

The log is the file `ddbs_2pc.log` in the working directory (change it with `DDBS_LOG`). Each line is `<epoch> <EVENT> <gtrid> <detail>`.

### DDL is not transactional

`CREATE TABLE` cannot take part in XA, so creating a distributed table uses compensation: if any store fails, the tables already created in the previous stores are dropped.

## Requirements

- Linux
- `g++` and `make`
- MariaDB server (developed against MariaDB; XA is required)
- MariaDB Connector/C headers and library (`libmariadb-dev` on Debian/Ubuntu, `mariadb-libs` on Arch)

If your headers are not in `/usr/include/mysql/`, edit `CXXFLAGS` in the `Makefile`.

## Getting started

### 1. Create the stores

Run `sql/setup.sql` once per store, on the machine that will hold that store:

```bash
sudo mysql --init-command="SET @store='morelia_store'" < sql/setup.sql
```

(or `mysql -u root -p --init-command=... < sql/setup.sql`). To create another store on the same server, run it again with a different name. It is safe to repeat.

It creates the database (`client`, `address` and `store` tables) and the user `ddbs` with permissions only on the stores you created. It does not store any IP address.

If the stores are on different machines, allow connections to port 3306 (for example with `firewalld`):

```bash
sudo firewall-cmd --permanent --add-port=3306/tcp
sudo firewall-cmd --reload
```

### 2. Build

```bash
make
```

The binary is `build/ddbs`.

### 3. Run

```bash
./build/ddbs <store-ip> <store-db> <main-store-ip> <main-store-db>
```

| Argument | Meaning |
|---|---|
| `store-ip`, `store-db` | The store this terminal works with. |
| `main-store-ip`, `main-store-db` | The store whose node registry is updated first when a new store is added. |

Use the machine's real IP address, not `127.0.0.1`, when the network spans several machines: that is the address the other stores will use to reach it.

Example with one store:

```bash
./build/ddbs 192.168.1.10 morelia_store 192.168.1.10 morelia_store
```

### 4. Build the network

The registry starts empty. From the menu, choose **5. New store** and register each store by typing its IP and database name, **including the store you are connected to**. Until a store is registered, the operations that query the whole network do not see it.

## Menu

| Option | What it does |
|---|---|
| 1. New client | Saves a client and their address in this store, in one transaction. Rejects an RFC that already exists in any store. |
| 2. Update client | Updates a client of this store, locking the rows first. |
| 3. Search client | Lists all clients, or searches by name or RFC, across every store. |
| 4. New distributed table | Creates a table with the given columns in every store, or in none. |
| 5. New store | Registers a store in the network and copies the structure of the existing tables to it. |
| 6. Add record to a table | Inserts a record into a table of this store. |
| 7. View table records | Shows the records of a table in every store. |
| 8. Transfer client | Moves a client and their address to another store using 2PC. |
| 9. List all tables | Shows the tables of every store. |
| 0. Exit | |

## Configuration

| Variable | Default | Purpose |
|---|---|---|
| `DDBS_USER` | `ddbs` | Database user. |
| `DDBS_PASSWORD` | empty | Database password. |
| `DDBS_LOG` | `ddbs_2pc.log` | Path of the coordinator log. Keep it somewhere that survives a restart. |

## Project structure

```
.
├── main.cpp                  terminal menu
├── include/ddbs.h            declarations and shared types
├── src/
│   ├── dbInteractions.cpp    prepared statements, clients, stores, tables, queries across stores
│   ├── twoPhase.cpp          XA helpers, coordinator log, client transfer, startup recovery
│   └── initConnection.cpp    database connection and prompts
├── sql/setup.sql             creates one store and the application user
└── Makefile
```

## Known limitations

This is a learning project, not production software.

- **The log is a single point of failure.** If `ddbs_2pc.log` is lost, recovery cannot tell which transactions were committed, so it rolls back every prepared branch it finds.
- **A prepared branch keeps its locks** until the program runs again and resolves it. Other sessions that touch those rows wait.
- **Some operations are not atomic across stores.** Creating tables and adding stores use DDL, which cannot be part of XA. They are compensated or can be repeated, but a crash in the middle can leave partial work.
- **The RFC check is not atomic.** It is checked in every store before saving a client, but two clients with the same RFC created at the same moment in different stores could both pass the check.
- The coordinator is the terminal process: it is not replicated.
- Credentials default to a user without a password, intended only for a local test network.
- The node registry stores the host in a `VARCHAR(15)`, so only IPv4 addresses fit, and the port is fixed to 3306.

## License

GPL-3.0. See [LICENSE](LICENSE).