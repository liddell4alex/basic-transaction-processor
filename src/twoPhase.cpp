#include "ddbs.h"

#include <fstream>
#include <sstream>
#include <map>
#include <set>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <unistd.h>

// Bitacora del coordinador (mi programa)

// Ruta de la bitacora: variable de entorno DDBS_LOG, o ddbs_2pc.log
static const char *logPath() {
    const char *p = getenv("DDBS_LOG");
    return (p != NULL && p[0] != '\0') ? p : "ddbs_2pc.log";
}

// Agrega linea a la bitacora
// Formato: <segundos> <EVENTO> <gtrid> <detalle>
// 0 escrita en disco, 1 fallo
int logEvent(const char *event, const std::string &gtrid, const std::string &detail) {
    FILE *f = fopen(logPath(), "a");

    if(f == NULL) {
        return 1;
    }

    fprintf(f, "%ld %s %s %s\n", (long) time(NULL), event, gtrid.c_str(), detail.c_str());

    int bad = fflush(f);    // Del buffer del programa al SO
    if(fsync(fileno(f)) != 0) bad = 1;  // Del SO al disco
    if(fclose(f) != 0)        bad = 1;

    return bad ? 1 : 0;
}

// Transacciones XA

// Identificador único de una transaccion distribuida (gtrid)
std::string newGtrid() {
    static unsigned counter = 0;

    char buf[64];
    snprintf(buf, sizeof(buf), "ddbs-%ld-%d-%u", (long) time(NULL), (int) getpid(), counter++);

    return buf;
}

// Convierte texto a hexadecimal. MariaDB acepta los id XA como literales hex
static std::string toHex(const std::string &s) {
    static const char digits[] = "0123456789abcdef";
    std::string out;

    for(size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char) s[i];
        out += digits[c >> 4];
        out += digits[c & 15];
    }

    return out;
}

// El XID de una rama: la transaccion global (gtrid) y el nombre de la rama
// (bqual), que aquí es la base de datos de la tienda
static std::string xid(const std::string &gtrid, const std::string &bqual) {
    return "X'" + toHex(gtrid) + "', X'" + toHex(bqual) + "'";
}

static int runXa(MYSQL *conn, const std::string &sql, std::string &err) {
    if(mysql_query(conn, sql.c_str()) != 0) {
        err = mysql_error(conn);
        return 1;
    }

    return 0;
}

// Abre la rama de esta tienda. Todo lo que se ejecute despues en esta
// conexion pertenece a la transaccion hasta que se haga xaPrepare
int xaStart(MYSQL *conn, const std::string &gtrid, const std::string &bqual, std::string &err) {
    return runXa(conn, "XA START " + xid(gtrid, bqual), err);
}

// Fase 1: cierra la rama y la deja preparada. una rama preparada ya prometio
// que puede confirmar: sobrevive aunque el programa o la conexión se caigan
int xaPrepare(MYSQL *conn, const std::string &gtrid, const std::string &bqual, std::string &err) {
    if(runXa(conn, "XA END " + xid(gtrid, bqual), err) != 0) {
        return 1;
    }

    return runXa(conn, "XA PREPARE " + xid(gtrid, bqual), err);
}

// Fase 2: (decision: confirmar): hace definitivos los cambios de una rama ya preparada.
int xaCommit(MYSQL *conn, const std::string &gtrid, const std::string &bqual, std::string &err) {
    return runXa(conn, "XA COMMIT " + xid(gtrid, bqual), err);
}

// Fase 2: (decision: abortar): deshace una rama, este activa o ya preparada.
// XA ROLLBACK solo vale despues de XA END, así que primero se intenta cerrar
// la rama; si ya estaba cerrada este error se ignora
int xaRollback(MYSQL *conn, const std::string &gtrid, const std::string &bqual, std::string &err) {
    mysql_query(conn, ("XA END " + xid(gtrid, bqual)).c_str());

    return runXa(conn, "XA ROLLBACK " + xid(gtrid, bqual), err);
}

// Transferir un cliente entre tiendas
// El trabajo de a transferencia, ya dentro de las dos ramas XA: lee el cliente
// y su dirección en el origen (bloqueandolos), los borra ahí y los inserta en el
// destino. a = conexión de origen, b = coexión de destino
// Devuelve true si todo salio bien; si no, deja el motivo en err.
static bool transferWork(MYSQL *a, MYSQL *b, const char *rfc, std::string &err) {
    const char *params[] = { rfc };
    char **cl = NULL;
    char **ad = NULL;

    if(queryRow(a, "SELECT name, flname, mlname, rfc FROM client WHERE rfc = ? FOR UPDATE",
                params, 1, 4, &cl, err) != 0) {
        return false;
    }

    if(cl == NULL) {
        err = "El cliente no existe en la tienda de origen.";
        return false;
    }

    if(queryRow(a, "SELECT street, house_num, state, postal_code FROM address WHERE client = ? FOR UPDATE",
                params, 1, 4, &ad, err) != 0) {
        freeRow(cl, 4);
        return false;
    }

    if(ad == NULL) {
        err = "El cliente no tiene direccion registrada.";
        freeRow(cl, 4);
        return false;
    }

    const char *addrParams[] = { ad[0], ad[1], ad[2], ad[3], rfc };

    // Se borra primero la direccion, porque depende del cliente (llave foranea).
    // Si alguna sentencia falla, && corta y err trae el motivo.
    bool ok =
        execParams(a, "DELETE FROM address WHERE client = ?", params, 1, err) == 0 &&
        execParams(a, "DELETE FROM client WHERE rfc = ?", params, 1, err) == 0 &&
        execParams(b, "INSERT INTO client(name, flname, mlname, rfc) VALUES (?, ?, ?, ?)",
                   (const char **) cl, 4, err) == 0 &&
        execParams(b, "INSERT INTO address(street, house_num, state, postal_code, client) VALUES (?, ?, ?, ?, ?)",
                    addrParams, 5, err) == 0;

    freeRow(cl, 4);
    freeRow(ad, 4);

    return ok;
}

// Mueve un cliente de la tienda fromDb a la tienda toDb: o queda en el destino
// y desaparece del origen, o no cambia nada en ninguna.
// conn es una conexion cualquiera a la red (sirve para leer el registro de tiendas).
// Devuelve 0 si se completo, 1 si se cancelo (motivo en err) y 2 si la decision
// fue confirmar pero alguna tienda no respondio a tiempo: ya no se puede cancelar,
// y la recuperacion la terminara.
int transferClient(MYSQL *conn, const char *fromDb, const char *toDb, const char *rfc, std::string &err) {
    if(strcmp(fromDb, toDb) == 0) {
        err = "La tienda de origen y la de destino son la misma.";
        return 1;
    }

    // 1) Datos de conexion de las dos tiendas, tomados del registro.
    const char *names[] = { fromDb, toDb };
    std::vector<char **> stores;

    if(queryRows(conn, "SELECT host, db_name FROM store WHERE db_name IN (?, ?)",
                    names, 2, 2, stores, err) != 0) {
        return 1;
    }

    std::string fromHost;
    std::string toHost;

    for(size_t i = 0; i < stores.size(); i++) {
        if(strcmp(stores[i][1], fromDb) == 0) fromHost = stores[i][0];
        if(strcmp(stores[i][1], toDb)   == 0) toHost   = stores[i][0];

        freeRow(stores[i], 2);
    }

    if(fromHost.empty() || toHost.empty()) {
        err = "Una de las tiendas no esta registrada en la red.";
        return 1;
    }

    // 2) Una conexion propia por tienda: asi la conexion del menu nunca queda
    //    dentro de una transaccion XA.
    DBConfig src;
    src.host   = fromHost.c_str();
    src.user   = mainUser;
    src.passwd = mainPasswd;
    src.db     = fromDb;

    DBConfig dst;
    dst.host   = toHost.c_str();
    dst.user   = mainUser;
    dst.passwd = mainPasswd;
    dst.db     = toDb;

    MYSQL *a = initConnection(src);

    if(a == NULL) {
        err = "No se pudo conectar con la tienda de origen.";
        return 1;
    }

    MYSQL *b = initConnection(dst);

    if(b == NULL) {
        mysql_close(a);
        err = "No se pudo conectar con la tienda de destino.";
        return 1;
    }

    // 3) Inicio: se anota en la bitacora con las tiendas que participan.
    std::string gtrid = newGtrid();
    std::string who   = fromHost + "/" + fromDb + ";" + toHost + "/" + toDb;
    std::string ignored;

    if(logEvent("BEGIN", gtrid, who) != 0) {
        mysql_close(a);
        mysql_close(b);
        err = "No se pudo escribir en la bitacora; transferencia cancelada.";
        return 1;
    }

    // 4) FASE 1: abrir las dos ramas, hacer el trabajo y preparar las dos.
    bool prepared =
        xaStart(a, gtrid, fromDb, err) == 0 &&
        xaStart(b, gtrid, toDb, err) == 0 &&
        transferWork(a, b, rfc, err) &&
        xaPrepare(a, gtrid, fromDb, err) == 0 &&
        xaPrepare(b, gtrid, toDb, err) == 0;

    // Si algo fallo: decision ABORT, se deshacen las dos ramas.
    if(!prepared) {
        logEvent("ABORT", gtrid, "");
        xaRollback(a, gtrid, fromDb, ignored);
        xaRollback(b, gtrid, toDb, ignored);
        logEvent("END", gtrid, "");

        mysql_close(a);
        mysql_close(b);
        return 1;
    }

    // 5) DECISION: las dos estan preparadas. La decision COMMIT se escribe en
    //    disco ANTES de avisarle a ninguna tienda. Si no se puede guardar, se cancela.
    if(logEvent("COMMIT", gtrid, "") != 0) {
        err = "No se pudo escribir la decision en la bitacora; transferencia cancelada.";

        xaRollback(a, gtrid, fromDb, ignored);
        xaRollback(b, gtrid, toDb, ignored);

        mysql_close(a);
        mysql_close(b);
        return 1;
    }

    // 6) FASE 2: confirmar en las dos tiendas.
    bool committedA = xaCommit(a, gtrid, fromDb, ignored) == 0;
    bool committedB = xaCommit(b, gtrid, toDb, ignored) == 0;

    mysql_close(a);
    mysql_close(b);

    if(!committedA || !committedB) {
        err = "La transferencia fue confirmada, pero una tienda no respondio. Se completara al recuperar.";
        return 2;
    }

    logEvent("END", gtrid, "");
    return 0;
}

// ---------------------------------------------------------------------------
// Recuperacion al arrancar
// ---------------------------------------------------------------------------

// Lo que la bitacora dice de una transaccion.
struct LogTx {
    bool commit;   // se decidio confirmar
    bool ended;    // ya termino por completo
};

// Lee la bitacora completa y devuelve, por cada gtrid, lo que se anoto.
static std::map<std::string, LogTx> readLog() {
    std::map<std::string, LogTx> txs;
    std::ifstream f(logPath());
    std::string line;

    while(std::getline(f, line)) {
        std::istringstream in(line);
        std::string when, event, gtrid;

        if(!(in >> when >> event >> gtrid)) {
            continue;
        }

        LogTx &t = txs[gtrid];      // si no existe, se crea con los dos en false

        if(event == "COMMIT") t.commit = true;
        if(event == "END")    t.ended  = true;
    }

    return txs;
}

// Resuelve las transacciones que quedaron a medias por una caida. Para cada
// rama que haya quedado PREPARADA en alguna tienda:
//   - si la bitacora tiene COMMIT para su transaccion -> se confirma;
//   - si no (sin decision, o ABORT)                    -> se deshace.
// Devuelve cuantas cosas hubo que atender o avisar (0 = todo estaba limpio).
int recoverTransactions(MYSQL *conn) {
    std::map<std::string, LogTx> txs = readLog();
    std::string err;
    std::vector<char **> stores;

    if(queryRows(conn, "SELECT host, db_name FROM store ORDER BY store_id",
                    NULL, 0, 2, stores, err) != 0) {
        fprintf(stdout, "RECUPERACION: no se pudo leer el registro de tiendas: %s\n", err.c_str());
        return 1;
    }

    int committed = 0;
    int rolledBack = 0;
    bool allReachable = true;
    std::set<std::string> failed;

    for(size_t i = 0; i < stores.size(); i++) {
        DBConfig node;
        node.host   = stores[i][0];
        node.user   = mainUser;
        node.passwd = mainPasswd;
        node.db     = stores[i][1];

        MYSQL *connNode = initConnection(node);

        if(connNode == NULL) {
            allReachable = false;
            continue;
        }

        if(mysql_query(connNode, "XA RECOVER") != 0) {
            allReachable = false;
            mysql_close(connNode);
            continue;
        }

        // Primero se juntan las ramas pendientes y luego se resuelven, porque no
        // se puede ejecutar otra sentencia mientras el resultado sigue abierto.
        std::vector<std::pair<std::string, std::string> > branches;   // (gtrid, bqual)
        MYSQL_RES *res = mysql_store_result(connNode);
        MYSQL_ROW row;

        while(res != NULL && (row = mysql_fetch_row(res))) {
            unsigned long *len = mysql_fetch_lengths(res);
            size_t glen = strtoul(row[1], NULL, 10);
            size_t blen = strtoul(row[2], NULL, 10);
            std::string data(row[3], len[3]);        // gtrid y bqual pegados

            if(data.size() < glen + blen) {
                continue;
            }

            std::string gtrid = data.substr(0, glen);
            std::string bqual = data.substr(glen, blen);

            // Solo ramas nuestras y de ESTA tienda (un servidor puede tener varias bases).
            if(gtrid.compare(0, 5, "ddbs-") == 0 && bqual == stores[i][1]) {
                branches.push_back(std::make_pair(gtrid, bqual));
            }
        }

        if(res != NULL) {
            mysql_free_result(res);
        }

        for(size_t k = 0; k < branches.size(); k++) {
            const std::string &gtrid = branches[k].first;
            const std::string &bqual = branches[k].second;

            std::map<std::string, LogTx>::iterator it = txs.find(gtrid);
            bool confirm = (it != txs.end() && it->second.commit);
            std::string e;

            if(confirm) {
                if(xaCommit(connNode, gtrid, bqual, e) == 0) committed++;
                else                                         failed.insert(gtrid);
            } else {
                if(xaRollback(connNode, gtrid, bqual, e) == 0) rolledBack++;
                else                                           failed.insert(gtrid);
            }
        }

        mysql_close(connNode);
    }

    for(size_t i = 0; i < stores.size(); i++) {
        freeRow(stores[i], 2);
    }

    // Si se pudo revisar toda la red y nada fallo, las transacciones que la
    // bitacora tenia sin terminar ya estan resueltas: se anota su END.
    if(allReachable) {
        for(std::map<std::string, LogTx>::iterator it = txs.begin(); it != txs.end(); ++it) {
            if(!it->second.ended && failed.count(it->first) == 0) {
                logEvent("END", it->first, "recuperado");
            }
        }
    }

    if(committed + rolledBack > 0) {
        fprintf(stdout, "RECUPERACION: se confirmaron %d rama(s) y se deshicieron %d rama(s) que quedaron pendientes.\n",
                committed, rolledBack);
    }

    if(!failed.empty()) {
        fprintf(stdout, "AVISO: %d transaccion(es) no se pudieron resolver; se reintentara al siguiente arranque.\n",
                (int) failed.size());
    }

    if(!allReachable) {
        fprintf(stdout, "AVISO: alguna tienda no respondio; sus transacciones pendientes se revisaran al siguiente arranque.\n");
    }

    return committed + rolledBack + (int) failed.size() + (allReachable ? 0 : 1);
}