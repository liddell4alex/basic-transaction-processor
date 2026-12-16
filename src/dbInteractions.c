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
    if((n > 0 && mysql_stmt_bind_param(stmt, bind.data()) != 0) || mysql_stmt_execute(stmt) != 0) {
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

// Función para ejecutar un statement con parámetros y obtener múltiples filas de resultados
int queryRows(MYSQL *conn, const char *sql, const char **params, int n, int ncols, std::vector<char **> &rows, std::string &err) {
    rows.clear(); // Limpiar el vector de filas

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

    while(1) {
        int rc = mysql_stmt_fetch(stmt); // Obtener la fila de resultados dada por mysql_stmt_store_result

        // Si no hay datos, cerrar el statement y retornar 0
        if(rc == MYSQL_NO_DATA) {
            break; // No hay más datos
        }

        // Si rc == 1 hubo error
        if(rc == 1) {
            err = mysql_stmt_error(stmt);
            mysql_stmt_close(stmt);

            for(size_t k = 0; k < rows.size(); k++) {
                freeRow(rows[k], ncols); // Liberar memoria de cada fila
            }
            rows.clear(); // Limpiar el vector de filas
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

        rows.push_back(copy); // Agregar la fila copiada al vector de filas
    }

    mysql_stmt_close(stmt); // Cerrar statement
    return 0; // Éxito
}

int queryRow(MYSQL *conn, const char *sql, const char **params, int n, int ncols, char ***row, std::string &err) {
    std::vector<char **> rows; // Vector para almacenar las filas obtenidas

    *row = NULL; // Inicializar el puntero de fila como NULL

    // Obtengo las filas usando queryRows
    if(queryRows(conn, sql, params, n, ncols, rows, err) != 0) {
        return 1; // Error
    }

    if(!rows.empty()) {
        *row = rows[0]; // Si hay al menos una fila, asignarla al puntero de fila

        for(size_t k = 1; k < rows.size(); k++) {
            freeRow(rows[k], ncols); // Liberar memoria de las filas restantes
        }
    }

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
    std::string err; // Variable para almacenar errores
    char **row = NULL; // Puntero para almacenar una fila obtenida de la base de datos

    const char *dbParams[] = { db }; // Parámetro para la consulta de la base de datos

    // 1. Comprobar que la base de datos de la tienda existe
    if(queryRow(connAct, "SELECT SCHEMA_NAME FROM information_schema.SCHEMATA WHERE SCHEMA_NAME = ?",
                dbParams, 1, 1, &row, err) != 0) {
        finish_with_message(err.c_str());
        return;
    }

    // Si row es NULL, significa que la base de datos no existe
    if(row == NULL) {   // No termino la conexión porque es la conexión a la tienda actual, y sigue en uso
        fprintf(stdout, "\nNO existe la base de datos de la tienda %s\n", db);
        fprintf(stdout, "Presiona enter para volver...");

        int ch; while ((ch = getchar()) != '\n' && ch != EOF);
        getchar();
        return;
    }

    freeRow(row, 1); // Liberar la memoria de la fila obtenida

    // 2. Conectar a la tienda principal para agregar la nueva tienda a la red
    DBConfig main_store;
    main_store.host   = mainStoreHost;
    main_store.user   = mainUser;
    main_store.passwd = mainPasswd;
    main_store.db     = mainStoreDB;
    MYSQL *connAux = initConnection(main_store); // Conectar a la tienda principal

    if(connAux == NULL) {
        return;
    }

    // 3. Si la tienda ya existe en la red, mostrar mensaje y salir
    if(queryRow(connAux, "SELECT store_id FROM store WHERE db_name = ?",
                dbParams, 1, 1, &row, err) != 0) {
        mysql_close(connAux);
        finish_with_message(err.c_str());
        return;
    }

    if(row != NULL) {
        freeRow(row, 1); // Liberar la memoria de la fila obtenida
        mysql_close(connAux); // Cerrar la conexión a la tienda principal

        fprintf(stdout, "\nLa tienda %s ya existe en la red\n", db);
        fprintf(stdout, "Presiona enter para volver...");

        int ch; while ((ch = getchar()) != '\n' && ch != EOF);
        getchar();
        return;
    }

    // 4. Si la tienda no existe en la red, agregarla a la tabla store de la tienda principal
    const char *storeParams[] = { host, db }; // Parámetros para la inserción de la nueva tienda

    if(execParams(connAux, "INSERT INTO store(host, db_name) VALUES (?, ?)",
                storeParams, 2, err) != 0) {
        mysql_close(connAux);
        finish_with_message(err.c_str());
        return;
    }

    // 5. Leer la lista completa de tiendas (incluyendo la nueva)
    std::vector<char **> stores; // Vector para almacenar las tiendas obtenidas

    if(queryRows(connAux, "SELECT store_id, host, db_name FROM store ORDER BY store_id",
                NULL, 0, 3, stores, err) != 0) {
        mysql_close(connAux);
        finish_with_message(err.c_str());
        return;
    }

    mysql_close(connAux); // Cerrar la conexión a la tienda principal

    // 6. Copiar la lista completa a cada tienda para que todas se conozcan
    int failed = 0;

    for(size_t k = 0; k < stores.size(); k++) {
        DBConfig node;
        node.host   = stores[k][1];
        node.user   = mainUser;
        node.passwd = mainPasswd;
        node.db     = stores[k][2];
        MYSQL *connNode = initConnection(node);

        if(connNode == NULL) {
            failed++;
            continue;
        }

        for(size_t l = 0; l < stores.size(); l++) {
            const char *p[] = {
                stores[l][1], // host
                stores[l][2]  // db_name
            };

            if(execParams(connNode, "INSERT IGNORE INTO store(host, db_name) VALUES (?, ?)",
                        p, 2, err) != 0) {
                failed++;
                break;
            }
        }

        mysql_close(connNode); // Cerrar la conexión a la tienda actual
    }

    for(size_t k = 0; k < stores.size(); k++) {
        freeRow(stores[k], 3); // Liberar la memoria de cada fila obtenida
    }

    fprintf(stdout, "\nNueva tienda %s creada correctamente\n", db);

    if(failed > 0) {
        fprintf(stdout, "AVISO: no se pudo actualizar el registro en %d tienda(s)\n", failed);
    }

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

static void listClients(MYSQL *conn, const char *name, const char *rfc) {
    // Construir la consulta SQL para buscar clientes por nombre y RFC
    if(mysql_query(conn, "SELECT * FROM store") != 0) {
        finish_with_error(conn);
        return;
    }

    MYSQL_RES *resultStores = mysql_store_result(conn); // Obtener el resultado de la consulta
    MYSQL_ROW rowStores;    // Variable para almacenar cada fila del resultado
    DBConfig store; // Configuración de la tienda actual

    std::string namePattern = std::string("%") + name + "%"; // Patrón para buscar por nombre
    std::string rfcPattern = std::string("%") + rfc + "%";

    while((rowStores = mysql_fetch_row(resultStores))) {
        store.host   = rowStores[1];
        store.user   = mainUser;
        store.passwd = mainPasswd;
        store.db     = rowStores[2];
        MYSQL *remote = initConnection(store); // Conectar a la tienda actual

        // Si no se puede conectar a la tienda, continuar con la siguiente
        if(remote == NULL) {
            continue;
        }

        // Parámetros para la consulta de clientes
        const char *params[] = {
            namePattern.c_str(), // Parámetro para el nombre
            rfcPattern.c_str()   // Parámetro para el RFC
        };

        std::vector<char **> rows; // Vector para almacenar las filas obtenidas
        std::string err; // Variable para almacenar errores

        if(queryRows(remote, "SELECT c.name, c.flname, c.mlname, c.rfc, a.street, a.house_num, a.state, a.postal_code "
                            "FROM client c JOIN address a ON a.client = c.rfc "
                            "WHERE c.name LIKE ? AND c.rfc LIKE ? ORDER BY c.client_id",
                    params, 2, 8, rows, err) != 0) {
            finish_with_message(err.c_str());
            mysql_close(remote);
            continue;
        }

        fprintf(stdout, "\n---- TIENDA: %s ----\n", rowStores[2]);

        for(size_t k = 0; k < rows.size(); k++) {
            char **r = rows[k]; // Obtener la fila actual

            fprintf(stdout, "----------------------------\n"); 
            fprintf(stdout, "INFO: %s, %s, %s, %s\n", r[0], r[1], r[2], r[3]); 
            fprintf(stdout, "DIR.: %s, %s, %s, %s\n", r[4], r[5], r[6], r[7]); 
            fprintf(stdout, "----------------------------\n\n"); 

            freeRow(r, 8); // Liberar la memoria de la fila actual
        }

        mysql_close(remote); // Cerrar la conexión a la tienda actual
    }

    mysql_free_result(resultStores); // Liberar el resultado de la consulta de tiendas
}

void showAllClients(MYSQL *conn) {
    listClients(conn, "", ""); // Llamar a listClients con cadenas vacías para mostrar todos los clientes

    // Espera a que el usuario presione enter antes de continuar
    fprintf(stdout, "\nPresiona enter para volver...");
    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    getchar();
}

void searchClient(MYSQL *conn) {
    char name[200] = "";
    char rfc[14] = "";

    fprintf(stdout, "Buscar por nombre (dejar vacío para omitir): "); fflush(stdout);
    fgets(name, sizeof(name), stdin);
    name[strcspn(name, "\n")] = '\0'; // Eliminar el salto de línea al final de la cadena

    fprintf(stdout, "Buscar por RFC (dejar vacío para omitir): "); fflush(stdout);
    fgets(rfc, sizeof(rfc), stdin);
    rfc[strcspn(rfc, "\n")] = '\0'; // Eliminar el salto de línea al final de la cadena

    listClients(conn, name, rfc); // Llamar a listClients con los parámetros ingresados por el usuario

    fprintf(stdout, "\nPresiona enter para volver...");
    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    getchar();
}