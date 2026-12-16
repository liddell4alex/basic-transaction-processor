#include "ddbs.h"

#include <cstdio>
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