#include "ddbs.h"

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