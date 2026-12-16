#include "ddbs.h"
#include <iostream>
#include <cstring>
#include <vector>

char **copyRow(MYSQL_ROW row, int fields) {
    char **copy = new char*[fields];

    for(int i = 0; i < fields; i++) {
        const char *value = row[i] ? row[i] : "";
        copy[i] = new char[strlen(value) + 1];
        strcpy(copy[i], value);
    }

    return copy;
}

static MYSQL_STMT *runStmt(MYSQL *conn, const char *sql, const char **params, int n, std::string &err) {
    MYSQL_STMT *stmt = mysql_stmt_init(conn);   // Inizializar statement

    if(stmt == NULL) {
        err = mysql_error(conn);
        return NULL;
    }

    // Preparar statement
    if(mysql_stmt_prepare(stmt, sql, strlen(sql)) != 0) {
        err = mysql_stmt_error(stmt);
        mysql_stmt_close(stmt);
        return NULL;
    }

    std::vector<MYSQL_BIND> bind(n);  // Vector para almacenar los parámetros
    std::vector<unsigned long> lengths(n); // Vector para almacenar las longitudes de los parámetros

    // Configurar los parámetros
    for(int i = 0; i < n; i++) {
        lengths[i] = strlen(params[i]); // Longitud del parámetro

        memset(&bind[i], 0, sizeof(MYSQL_BIND)); // Inicializar bind con 0's
        bind[i].buffer_type = MYSQL_TYPE_STRING; // Tipo de dato
        bind[i].buffer = (void *)params[i];      // Valor del parámetro
        bind[i].buffer_length = lengths[i];      // Longitud del parámetro
        bind[i].length = &lengths[i];            // Puntero a la longitud
    }

    // Vincular parámetros y ejecutar statement
    if(mysql_stmt_bind_param(stmt, bind.data()) != 0 || mysql_stmt_execute(stmt) != 0) {
        err = mysql_stmt_error(stmt);
        mysql_stmt_close(stmt);
        return NULL;
    }

    return stmt;
}

// Función para ejecutar un statement con parámetros y manejar errores
int execParams(MYSQL *conn, const char *sql, const char **params, int n, std::string &err) {
    MYSQL_STMT *stmt = runStmt(conn, sql, params, n, err);  // Ejecutar statement con parámetros

    if(stmt == NULL) {
        return 1; // Error
    }

    // Si el statement devuelve resultados, almacenarlos
    if(mysql_stmt_field_count(stmt) > 0) {
        mysql_stmt_store_result(stmt); // Almacenar resultados si hay campos
    }

    mysql_stmt_close(stmt); // Cerrar statement
    return 0; // Éxito
}

// Función para ejecutar un statement con parámetros y obtener una fila de resultados
int queryRow(MYSQL *conn, const char *sql, const char **params, int n, int ncols, char ***row, std::string &err) {
    *row = NULL; // Inicializar row como NULL

    MYSQL_STMT *stmt = runStmt(conn, sql, params, n, err); // Ejecutar statement con parámetros

    if(stmt == NULL) {
        return 1; // Error
    }

    std::vector<MYSQL_BIND> res(ncols); // Vector para almacenar los resultados
    std::vector<unsigned long> lens(ncols); // Vector para almacenar las longitudes de los resultados

    // Configurar los resultados
    for(int i = 0; i < ncols; i++) {
        memset(&res[i], 0, sizeof(MYSQL_BIND)); // Inicializar bind con 0's

        res[i].buffer_type = MYSQL_TYPE_STRING; // Tipo de dato
        res[i].length = &lens[i];                // Puntero a la longitud
    }

    // Vincular resultados
    if(mysql_stmt_bind_result(stmt, res.data()) != 0 || mysql_stmt_store_result(stmt) != 0) {
        err = mysql_stmt_error(stmt);
        mysql_stmt_close(stmt);
        return 1; // Error
    }

    int rc = mysql_stmt_fetch(stmt); // Obtener la fila de resultados dada por mysql_stmt_store_result

    // Si no hay datos, cerrar el statement y retornar 0
    if(rc == MYSQL_NO_DATA) {
        mysql_stmt_close(stmt);
        return 0; // No hay datos
    }

    // Si rc == 1 hubo error
    if(rc == 1) {
        err = mysql_stmt_error(stmt);
        mysql_stmt_close(stmt);
        return 1; // Error
    }

    char **copy = new char*[ncols]; // Crear un arreglo para almacenar los resultados

    for(int i = 0; i < ncols; i++) {
        copy[i] = new char[lens[i] + 1]; // Crear espacio para cada resultado
        copy[i][0] = '\0'; // Inicializar como cadena vacía

        if(lens[i] > 0) {
            MYSQL_BIND one;
            memset(&one, 0, sizeof(MYSQL_BIND)); // Inicializar bind con 0's
            one.buffer_type = MYSQL_TYPE_STRING; // Tipo de dato
            one.buffer = copy[i]; // Buffer para almacenar el resultado
            one.buffer_length = lens[i]; // Longitud del buffer

            // El 0 es para leer desde el inicio de la columna
            mysql_stmt_fetch_column(stmt, &one, i, 0); // Obtener el resultado de la columna i
            copy[i][lens[i]] = '\0'; // Asegurar que sea una cadena terminada en NULL
        }
    }

    mysql_stmt_close(stmt); // Cerrar statement
    *row = copy; // Asignar el arreglo de resultados a row
    return 0; // Éxito
}

// Función para liberar la memoria de una fila obtenida con queryRow
void freeRow(char **row, int ncols) {
    if(row == NULL) return; // Si row es NULL, no hacer nada

    for(int i = 0; i < ncols; i++) {
        delete[] row[i]; // Liberar cada cadena
    }
    delete[] row; // Liberar el arreglo de punteros
}

void newStore(const char *host, const char *db, const char* mainStoreHost, const char* mainStoreDB, MYSQL *connAct) {
    char query[1000];
    MYSQL_RES *result;
    MYSQL_ROW row;
    
    // Checando si ya se inicializó la base de datos en la tienda actual
    snprintf(query, sizeof(query), "SELECT SCHEMA_NAME FROM information_schema.SCHEMATA WHERE SCHEMA_NAME = '%s'", db);

    if(mysql_query(connAct, query) != 0) {
        finish_with_error(connAct);
        return;
    } else {
        result = mysql_store_result(connAct);
    }
    
    if(mysql_num_rows(result) == 0) { 
        fprintf(stdout, "No existe la base de datos de la tienda %s\n", db); getchar();
        mysql_close(connAct);
        mysql_free_result(result);
        return;
    }
 
    // Conect main store
    DBConfig main_store;
    main_store.host   = mainStoreHost;
    main_store.user   = mainUser;
    main_store.passwd = mainPasswd;
    main_store.db     = mainStoreDB;
    MYSQL *connAux = initConnection(main_store);

    // Si ya existe la sucursal retorna
    snprintf(query, sizeof(query), "SELECT * FROM store WHERE db_name = '%s'", db);

    if(mysql_query(connAux, query) != 0) {
        finish_with_error(connAux);
        return;
    } else {
        result = mysql_store_result(connAux);
    }
    
    if(mysql_num_rows(result) > 0) {
        mysql_close(connAux);
        mysql_free_result(result);
        
        fprintf(stdout, "\nYa existe la tienda %s\n", db); 
        fprintf(stdout, "Presiona enter para volver...");
        
        int ch; while ((ch = getchar()) != '\n' && ch != EOF);
        getchar();
        return;
    }


    // Add new store to main store
    snprintf(query, sizeof(query), "INSERT INTO store(host, db_name)    \
                                    VALUES ('%s','%s')", host, db);
     
    if(mysql_query(connAux, query) != 0) {
        finish_with_error(connAux);
        return;
    }
   

    // Recolecting conection configs from the main store
    if(mysql_query(connAux, "SELECT * FROM store;") != 0) {
        finish_with_error(connAux);
        return;
    } else {
        result = mysql_store_result(connAux);
        mysql_close(connAux);
    }



    // Conectandome y agregando la sucursal actual
    int numStores = mysql_num_rows(result);
    for(int i = 0; i < numStores; i++) {
        // Store actual
        mysql_data_seek(result, i);
        row = mysql_fetch_row(result);

        DBConfig store;
        store.host   = row[1];
        store.user   = mainUser;
        store.passwd = mainPasswd;
        store.db     = row[2];
        connAux = initConnection(store);

        if(connAux == NULL) {
            continue;
        }

        // Itero sobre cada tienda agregando todas las demas existentes
        mysql_data_seek(result, 0);
        while((row = mysql_fetch_row(result))) {
            snprintf(query, sizeof(query), "INSERT IGNORE INTO store(host, db_name) \
                                    VALUES ('%s','%s')", row[1], row[2]);
    
            if(mysql_query(connAux, query) != 0) {
                continue;
            }

        }

        mysql_close(connAux);
    }

    mysql_free_result(result);

    fprintf(stdout, "\nNueva tienda %s creada correctamente\n", db);
    fprintf(stdout, "Presiona enter para volver...");
    
    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    getchar();
}

void newClient(Client *c, MYSQL *conn) {
    std::string err;    // Variable para almacenar errores

    // Inicia una transacción para asegurar que ambas inserciones (cliente y dirección) se realicen juntas
    if(mysql_query(conn, "START TRANSACTION") != 0) {
        finish_with_error(conn);
        return;
    }

    // Parámetros para la inserción del cliente
    const char *clientParams[] = {
        c->client[0], // name
        c->client[1], // flname
        c->client[2], // mlname
        c->client[3]  // rfc
    };

    // Ejecuta la inserción del cliente en la tabla client, si falla hace rollback y muestra el error
    if(execParams(conn, "INSERT INTO client(name, flname, mlname, rfc) \
                            VALUES (?, ?, ?, ?)",
                clientParams, 4, err) != 0) {
        mysql_query(conn, "ROLLBACK");
        finish_with_message(err.c_str());
        return;
    }

    // Parámetros para la inserción de la dirección
    const char *addrParams[] = {
        c->addr[0], // street
        c->addr[1], // house_num
        c->addr[2], // state
        c->addr[3], // postal_code
        c->client[3]  // rfc
    };

    // Ejecuta la inserción de la dirección en la tabla address, si falla hace rollback y muestra el error
    if(execParams(conn, "INSERT INTO address(street, house_num, state, postal_code, client) \
                        VALUES (?, ?, ?, ?, ?)",
                    addrParams, 5, err) != 0) {
        mysql_query(conn, "ROLLBACK");
        finish_with_message(err.c_str());
        return;
    }

    if(mysql_query(conn, "COMMIT") != 0) {
        mysql_query(conn, "ROLLBACK");
        finish_with_error(conn);
        return;
    }

    fprintf(stdout, "\nCliente %s %s %s agregado correctamente\n", c->client[0], c->client[1], c->client[2]);
    fprintf(stdout, "Presiona enter para volver...");

    // Espera a que el usuario presione enter antes de continuar
    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    getchar();
}


void updateClient(Client *c, MYSQL *conn) {
    std::string err;   // Variable para almacenar errores

    // Inicia una transacción para asegurar que ambas actualizaciones (cliente y dirección) se realicen juntas
    if(mysql_query(conn, "START TRANSACTION") != 0) {
        finish_with_error(conn);
        return;
    }

    // RFC del cliente a bloquear
    const char *lockParams[] = { c->client[4] }; // [4] porque en la tabla client, el RFC es el quinto campo (índice 4)

    // Bloquea el registro del cliente para evitar que otros procesos lo modifiquen mientras se actualiza
    if(execParams(conn, "SELECT * FROM client \
                        WHERE rfc = ? FOR UPDATE",
                lockParams, 1, err) != 0) {
        mysql_query(conn, "ROLLBACK");
        finish_with_message(err.c_str());
        return;
    }

    // Parámetros para la inserción del cliente
    const char *clientParams[] = {
        c->client[0], // name
        c->client[1], // flname
        c->client[2], // mlname
        c->client[3]  // rfc
    };

    // Ejecuta la actualización del cliente en la tabla client, si falla hace rollback y muestra el error
    if(execParams(conn, "UPDATE client SET name = ?, flname = ?, mlname = ? \
                        WHERE rfc = ?",
                clientParams, 4, err) != 0) {
        mysql_query(conn, "ROLLBACK");
        finish_with_message(err.c_str());
        return;
    }
    
    // Parámetros para la inserción de la dirección
    const char *addrParams[] = {
        c->addr[0], // street
        c->addr[1], // house_num
        c->addr[2], // state
        c->addr[3], // postal_code
        c->client[3]  // rfc
    };

    // Ejecuta la actualización de la dirección en la tabla address, si falla hace rollback y muestra el error
    if(execParams(conn, "UPDATE address SET street = ?, house_num = ?, state = ?, postal_code = ? \
                        WHERE client = ?",
                addrParams, 5, err) != 0) {
        mysql_query(conn, "ROLLBACK");
        finish_with_message(err.c_str());
        return;
    }

    if(mysql_query(conn, "COMMIT") != 0) {
        mysql_query(conn, "ROLLBACK");
        finish_with_error(conn);
        return;
    }
    
    fprintf(stdout, "\nCliente %s %s %s actualizado correctamente\n", c->client[1], c->client[2], c->client[3]);
    fprintf(stdout, "Presiona enter para volver...");
   
    // Espera a que el usuario presione enter antes de continuar
    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    getchar();
}

// Función para obtener un cliente y su dirección a partir de su RFC
Client *getClient(char *rfc, MYSQL *conn) {
    std::string err;   // Variable para almacenar errores
    char **rowClient = NULL;
    char **rowAddr = NULL;

    const char *params[] = { rfc }; // Parámetro para la consulta

    if(queryRow(conn, "SELECT * FROM client \
                    WHERE rfc = ?", params, 1, 5, &rowClient, err) != 0) {
        finish_with_message(err.c_str());
        return NULL;
    }

    if(rowClient != NULL) {
        if(queryRow(conn, "SELECT * FROM address \
                        WHERE client = ?", params, 1, 6, &rowAddr, err) != 0) {
            freeRow(rowClient, 5);
            finish_with_message(err.c_str());
            return NULL;
        }
    }

    if(rowClient == NULL || rowAddr == NULL) {
        freeRow(rowClient, 5);
        freeRow(rowAddr, 6);

        fprintf(stdout, "\nEl cliente no existe...\n");
        fprintf(stdout, "Presiona enter para volver...");
    
        int ch; while ((ch = getchar()) != '\n' && ch != EOF);
        getchar();
        return NULL;
    }

    Client *c = new Client;
    c->client = rowClient;
    c->addr = rowAddr;

    return c;
}

int newTable(char *q, MYSQL *conn) {
    char query[1000];
    MYSQL_RES *result;
    MYSQL_ROW row;
    DBConfig store;
    
    snprintf(query, sizeof(query), "SELECT * FROM store");
    
    if(mysql_query(conn, query) != 0) {
        finish_with_error(conn);
        return 1;
    }
    
    result = mysql_store_result(conn);

    while((row = mysql_fetch_row(result))) {
        store.host   = row[1];
        store.user   = mainUser;
        store.passwd = mainPasswd;
        store.db     = row[2];
        conn = initConnection(store);
        
        if(mysql_query(conn, q) != 0) {
            fprintf(stderr, "Error: %s\n", mysql_error(conn));
            mysql_free_result(result);
            mysql_close(conn);

            return 1;
        } 

        mysql_close(conn);
    }

    return 0;
}

void showAllClients(MYSQL *conn) {
    char query[1000];
    Client *c; 
    MYSQL_RES *resultStores;
    MYSQL_ROW rowStores;
    MYSQL_RES *resultClient;
    MYSQL_ROW rowClient;
    DBConfig store;
 
    snprintf(query, sizeof(query), "SELECT * FROM store");
    
    if(mysql_query(conn, query) != 0) {
        finish_with_error(conn);
        return;
    }
    
    resultStores = mysql_store_result(conn);
    
    while((rowStores = mysql_fetch_row(resultStores))) {
        store.host   = rowStores[1];
        store.user   = mainUser;
        store.passwd = mainPasswd;
        store.db     = rowStores[2];
        conn = initConnection(store);
    
        snprintf(query, sizeof(query), "SELECT * FROM client");
    
        if(mysql_query(conn, query) != 0) {
            finish_with_error(conn);
            mysql_free_result(resultStores);
            return;
        }
        
        resultClient = mysql_store_result(conn);
             
        fprintf(stdout, "\n---- TIENDA: %s ----\n", rowStores[2]);
        while((rowClient = mysql_fetch_row(resultClient))) {

            c = getClient(rowClient[4], conn);
            
            fprintf(stdout, "----------------------------\n"); 
            fprintf(stdout, "INFO: %s, %s, %s, %s\n", c->client[1], c->client[2], c->client[3], c->client[4]); 
            fprintf(stdout, "DIR.: %s, %s, %s, %s\n", c->addr[1], c->addr[2], c->addr[3], c->addr[4]); 
            fprintf(stdout, "----------------------------\n\n"); 
    
            for(int i = 0; i < 5; i++) { 
                delete[] c->client[i];
            }
            for(int i = 0; i < 6; i++) { 
                delete[] c->addr[i];
            }
            delete[] c->client;
            delete[] c->addr; 
            delete c;
        } 
    
        mysql_free_result(resultClient);
        mysql_close(conn);
    }

    mysql_free_result(resultStores);
            
    fprintf(stdout, "\nPresiona enter para volver..."); 
    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    getchar();
}

void searchClient(MYSQL *conn) {
    char query[1000];
    char name[200] = "";
    char rfc[13] = "";

    Client *c;
    
    MYSQL_RES *resultStores;
    MYSQL_ROW rowStores;
    MYSQL_RES *resultClient;
    MYSQL_ROW rowClient;

    DBConfig store;
    
    snprintf(query, sizeof(query), "SELECT * FROM store");
    
    if(mysql_query(conn, query) != 0) {
        finish_with_error(conn);
        return;
    }
    
    resultStores = mysql_store_result(conn);
    
    fprintf(stdout, "Buscar por nombre: "); fflush(stdout);
    fgets(name, sizeof(name), stdin);
    name[strcspn(name, "\n")] = '\0';
    
    fprintf(stdout, "Buscar por RFC: "); fflush(stdout);
    fgets(rfc, sizeof(rfc), stdin);
    rfc[strcspn(rfc, "\n")] = '\0';

    while((rowStores = mysql_fetch_row(resultStores))) {
        store.host   = rowStores[1];
        store.user   = mainUser;
        store.passwd = mainPasswd;
        store.db     = rowStores[2];
        conn = initConnection(store);
        
        snprintf(query, sizeof(query), "SELECT * FROM client        \
                                        WHERE name LIKE '%%%s%%'    \
                                        AND rfc LIKE '%%%s%%'",
        name, rfc);
    
        if(mysql_query(conn, query) != 0) {
            finish_with_error(conn);
            mysql_free_result(resultStores);
            mysql_free_result(resultClient);
            return;
        }

        resultClient = mysql_store_result(conn);

        fprintf(stdout, "---- TIENDA: %s ----\n", rowStores[2]);
        while((rowClient = mysql_fetch_row(resultClient))) {
            c = getClient(rowClient[4], conn);
            
            fprintf(stdout, "----------------------------\n"); 
            fprintf(stdout, "INFO: %s, %s, %s, %s\n", c->client[1], c->client[2], c->client[3], c->client[4]); 
            fprintf(stdout, "DIR.: %s, %s, %s, %s\n", c->addr[1], c->addr[2], c->addr[3], c->addr[4]); 
            fprintf(stdout, "----------------------------\n\n"); 
    
            for(int i = 0; i < 5; i++) { 
                delete[] c->client[i];
            }
            for(int i = 0; i < 6; i++) { 
                delete[] c->addr[i];
            }
            delete[] c->client;
            delete[] c->addr; 
            delete c;
        } 

        mysql_free_result(resultClient);
        mysql_close(conn);
    }

    mysql_free_result(resultStores);
            
    fprintf(stdout, "\nPresiona enter para volver..."); 
    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    getchar();
}