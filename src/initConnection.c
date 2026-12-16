#include "ddbs.h"

void finish_with_message(const char *msg) {
    fprintf(stdout, "\n");
    fprintf(stdout, "%s\n", msg);
    
    fprintf(stdout, "Presiona enter para volver...");
    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    getchar();
}

void finish_with_error(MYSQL *conn) {
    finish_with_message(mysql_error(conn));
}

MYSQL *initConnection(const DBConfig &dbconfig) {
    // Instance and Init connection
    MYSQL *conn = mysql_init(0);
    
    if(conn == NULL) {
        fprintf(stderr, "Error: No se pudo inicializar la conexión\n");
        return NULL;
    }

    // Connect to database
    if(!mysql_real_connect(
        conn,               // Connection
        dbconfig.host,      // Host
        dbconfig.user,      // User
        dbconfig.passwd,    // Password
        dbconfig.db,        // Database
        3306,               // Port
        NULL,               // Path to socket file
        0                   // Additional options
    )) {
        fprintf(stderr, "Error: %s\n", mysql_error(conn));
        mysql_close(conn);
        return NULL;
    }

    return conn;
}