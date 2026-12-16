#ifndef DDBS_H
#define DDBS_H

#include <mysql/mysql.h>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>

// Credenciales: se leen de variables de entorno (con valores por defecto)
inline const char* mainUser   = getenv("DDBS_USER")     ? getenv("DDBS_USER")     : "ddbs";
inline const char* mainPasswd = getenv("DDBS_PASSWORD") ? getenv("DDBS_PASSWORD") : "";

typedef struct DBConfig {
    const char* host;
    const char* user;
    const char* passwd;
    const char* db;
} DBConfig;

typedef struct Client {
    char **client;
    char **addr; 
} Client;

void finish_with_message(const char *msg);  // Para mostrar mensajes
void finish_with_error(MYSQL *conn);    // Para mostrar mensajes de error

void pauseEnter(const char *msg = "Presiona enter para volver...");

int execParams(MYSQL *conn, const char *sql, const char **params, int n, std::string &err);

// Para recuperar filas
int queryRows(MYSQL *conn, const char *sql, const char **params, int n, int ncols, std::vector<char **> &rows, std::string &err);
int queryRow(MYSQL *conn, const char *sql, const char **params, int n, int ncols, char ***row, std::string &err);
void freeRow(char **row, int ncols);

MYSQL *initConnection(const DBConfig &dbconfig);

void newStore(const char *host, const char *db, const char* mainStoreHost, const char* mainStoreDB, MYSQL *connAct);

void newClient(Client *c, MYSQL *conn);

void updateClient(Client *c, MYSQL *conn);

Client *getClient(char *rfc, MYSQL *conn);

// Para nueva tabla
bool validIdentifier(const char *s);
int newTable(const char *name, const char *columns, MYSQL *conn);

// Para agregar registro
int getColumns(MYSQL *conn, const char *table, std::vector<char **> &cols, std::string &err);
int insertRow(MYSQL *conn, const char *table, const std::vector<std::string> &names, const std::vector<const char *> &values, std::string &err);

void listRows(MYSQL *conn, const char *table);

int copyStructure(MYSQL *src, MYSQL *dst, std::string &err);

void listTables(MYSQL *conn);

void showAllClients(MYSQL *conn);

void searchClient(MYSQL *conn);

int rfcExistsAnywhere(MYSQL *conn, const char *rfc, std::string &foundIn, std::string &err);

// Para 2PC (XA)
std::string newGtrid();
int logEvent(const char *event, const std::string &gtrid, const std::string &detail);
int xaStart(MYSQL *conn, const std::string &gtrid, const std::string &bqual, std::string &err);
int xaPrepare(MYSQL *conn, const std::string &gtrid, const std::string &bqual, std::string &err);
int xaCommit(MYSQL *conn, const std::string &gtrid, const std::string &bqual, std::string &err);
int xaRollback(MYSQL *conn, const std::string &gtrid, const std::string &bqual, std::string &err);

int transferClient(MYSQL *conn, const char *fromDb, const char *toDb, const char *rfc, std::string &err);

int recoverTransactions(MYSQL *conn);

#endif /* DDBS_H */