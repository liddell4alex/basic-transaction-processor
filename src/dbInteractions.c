#include "ddbs.h"
#include <iostream>
#include <cstring>
#include <vector>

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
        memset(&bind[i], 0, sizeof(MYSQL_BIND));

        // Parametro NULL se manda NULL de SQL
        if(params[i] == NULL) {
            lengths[i] = 0;
            bind[i].buffer_type = MYSQL_TYPE_NULL;
            continue;
        }

        lengths[i] = strlen(params[i]);

        // Configurando parametros
        bind[i].buffer_type = MYSQL_TYPE_STRING;
        bind[i].buffer = (void *) params[i];
        bind[i].buffer_length = lengths[i];
        bind[i].length = &lengths[i];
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

    // 3.5. Copiar la estructura de las tablas de usuario a la nueva tienda
    DBConfig newNode;
    newNode.host   = host;
    newNode.user   = mainUser;
    newNode.passwd = mainPasswd;
    newNode.db     = db;
    MYSQL *connNew = initConnection(newNode);

    if(connNew == NULL) {
        mysql_close(connAux);
        return;
    }

    if(copyStructure(connAct, connNew, err) != 0) {
        mysql_close(connNew);
        mysql_close(connAux);
        finish_with_message(err.c_str());
        return;
    }

    mysql_close(connNew);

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
    std::string foundIn;    // Cliente ya existe

    // El RFC debe ser unico en toda la red: se revisa en todas las tiendas
    int exists = rfcExistsAnywhere(conn, c->client[3], foundIn, err);

    if(exists == 1) {
        std::string msg = "Este RFC ya está registrado en la tienda " + foundIn + ".";
        finish_with_message(msg.c_str());
        return;
    }

    if(exists == 2) {
        finish_with_message(err.c_str());
        return;
    }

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
    char **locked = NULL;

    // Bloquea el registro del cliente para evitar que otros procesos lo modifiquen mientras se actualiza
    if(queryRow(conn, "SELECT rfc FROM client \
                        WHERE rfc = ? FOR UPDATE",
                lockParams, 1, 1, &locked, err) != 0) {
        mysql_query(conn, "ROLLBACK");
        finish_with_message(err.c_str());
        return;
    }

    // El cliente no existe
    if(locked == NULL) {
        mysql_query(conn, "ROLLBACK");
        finish_with_message("El cliente no existe en esta tienda.");
        return;
    }

    freeRow(locked, 1);

    // Parámetros para la inserción del cliente
    const char *clientParams[] = {
        c->client[1], // name
        c->client[2], // flname
        c->client[3], // mlname
        c->client[4]  // rfc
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
        c->addr[1], // street
        c->addr[2], // house_num
        c->addr[3], // state
        c->addr[4], // postal_code
        c->client[4]  // rfc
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

        fprintf(stdout, "\nEl cliente no existe en esta tienda...\n");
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

// Para validar nombres de tablas
bool validIdentifier(const char *s) {
    size_t len = strlen(s);

    // Si el nombre de tabla es de tamaño válido
    if(len == 0 || len > 64) {
        return false;
    }

    // Nombre valido inicia con letra o _, y sigue con letras, numeros o _.
    for(size_t i = 0; i < len; i++) {
        bool letter = (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || s[i] == '_';
        bool digit = (s[i] >= '0' && s[i] <= '9');

        // Despues del primer caracter, 
        if(!letter && !(digit && i > 0)) {
            return false;
        }
    }

    return true;
}

// Crea la tabla en todas las tiendas o en ninguna. 0 exito, 1 fallo
int newTable(const char *name, const char *columns, MYSQL *conn) {
    std::string err;

    // Comprobar validez del nombre de tabla
    if(!validIdentifier(name)) {
        finish_with_message("Nombre de tabla invalido: solo letras, numeros y _, sin empezar con número (max. 64).");
        return 1;
    }

    std::vector<char **> stores;

    // Almacenar conexiones a tiendas en el vector stores
    if(queryRows(conn, "SELECT store_id, host, db_name FROM store ORDER BY store_id",
                NULL, 0, 3, stores, err) != 0) {
        finish_with_message(err.c_str());
        return 1;
    }

    // Formando las consultas DDL
    std::string createSql = std::string("CREATE TABLE `") + name + "` (" + columns + ")";
    std::string dropSql = std::string("DROP TABLE `") + name + "`";

    // Conexiones a las tiendas donde se creó la tabla (para deshacer)
    std::vector<MYSQL *> created;
    std::string failMsg;
    bool ok = true;

    // Recorriendo tiendas
    for(size_t i = 0; i < stores.size(); i++) {
        DBConfig node;
        node.host = stores[i][1];
        node.user = mainUser;
        node.passwd = mainPasswd;
        node.db = stores[i][2];
        MYSQL *connNode = initConnection(node);

        if(connNode == NULL) {
            failMsg = std::string("No se pudo conectar con la tienda ") + stores[i][2];
            mysql_close(connNode);
            ok = false;
            break;
        }

        // Crea las tablas
        if(mysql_query(connNode, createSql.c_str()) != 0) {
            failMsg = std::string("Tienda ") + stores[i][2] + ": " + mysql_error(connNode);
            mysql_close(connNode);
            ok = false;
            break;
        }

        // Almaceno la conexión
        created.push_back(connNode);
    }

    int undoFailed = 0; // Para saber si fallo el drop

    // Recorre las conexiones y si ok = false hace drop y cuenta cuantos drops fallaron
    for(size_t i = 0; i < created.size(); i++) {
        if(!ok && mysql_query(created[i], dropSql.c_str()) != 0) {
            undoFailed++;
        }

        mysql_close(created[i]);
    }

    // Limpia las filas de las tiendas
    for(size_t i = 0; i < stores.size(); i++) {
        freeRow(stores[i], 3);
    }

    // Si ok = false (falló algo)
    if(!ok) {
        if(undoFailed > 0) {    // Algun drop falló
            failMsg += "\nAVISO: no se pudo deshacer la tabla en " + std::to_string(undoFailed) + " tienda(s)";
        }

        finish_with_message(failMsg.c_str());
        return 1;
    }

    return 0;
}

// Tablas del sistema
static bool reservedTable(const char *name) {
    return strcmp(name, "client") == 0 || strcmp(name, "address") == 0 || strcmp(name, "store") == 0;
}

// Para encerrar un nombre entre comillas invertidas (duplicando las que tenga).
static std::string quoteIdent(const char *s) {
    std::string out = "`";

    for(const char *p = s; *p; p++) {
        if(*p == '`') out += "``";
        else out += *p;
    }

    return out + "`";
}

// Columnas que se pueden llenar a mano en una tabla de la tienda actual (sin
// las AUTO_INCREMENT ni las generadas). Cada fila de cols trae:
//   [0] nombre de la columna  [1] "YES"/"NO" (admite NULL)  [2] tipo de dato
// Si la tabla no existe, cols queda vacio. Devuelve 0 sin error, 1 con error.
int getColumns(MYSQL *conn, const char *table, std::vector<char **> &cols, std::string &err) {
    cols.clear();

    // Validar nombre de tabla
    if(!validIdentifier(table)) {
        err = "Nombre de tabla invalido.";
        return 1;
    }

    // Comprobar si el nombre no está reservado
    if(reservedTable(table)) {
        err = "La tabla es del sistema.";
        return 1;
    }

    // Parametros para la nueva tabla
    const char *params[] = { table };

    // Almaceno las columnas y sus características
    return queryRows(conn,
                    "SELECT COLUMN_NAME, IS_NULLABLE, DATA_TYPE FROM information_schema.COLUMNS "
                    "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = ? "
                    "AND EXTRA NOT LIKE '%auto_increment%' AND EXTRA NOT LIKE '%GENERATED%' "
                    "ORDER BY ORDINAL_POSITION",
                    params, 1, 3, cols, err);
}

// Para insertar fila; 0 exito, 1 fallo
int insertRow(MYSQL *conn, const char *table, const std::vector<std::string> &names, const std::vector<const char *> &values, std::string &err) {
    if(!validIdentifier(table) || reservedTable(table)) {
        err = "Tabla no permitida.";
        return 1;
    }

    // Confirma que el número de columnas y de valores a introducir sea igual
    if(names.size() != values.size()) {
        err = "Numero de columnas y de valores distinto.";
        return 1;
    }

    std::string cols;
    std::string marks;

    // Armo la query para la nueva tabla
    for(size_t i = 0; i < names.size(); i++) {
        if(i > 0) {
            cols += ", ";
            marks += ", ";
        }

        cols += quoteIdent(names[i].c_str());
        marks += "?";
    }

    std::string sql = "INSERT INTO " + quoteIdent(table) + " (" + cols + ") VALUES (" + marks + ")";

    std::vector<const char *> params(values);

    return execParams(conn, sql.c_str(), params.data(), (int) params.size(), err);
}

void listRows(MYSQL *conn, const char* table) {
    std::string err;

    if(!validIdentifier(table)) {
        finish_with_message("Nombre de tabla invalido.");
        return;
    }

    std::vector<char **> stores;

    // Recuperando conexiones a las tiendas
    if(queryRows(conn, "SELECT store_id, host, db_name FROM store ORDER BY store_id",
                NULL, 0, 3, stores, err) != 0) {
        finish_with_message(err.c_str());
        return;
    }

    std::string selectSql = "SELECT * FROM " + quoteIdent(table) + " LIMIT 100";

    for(size_t s = 0; s < stores.size(); s++) {
        fprintf(stdout, "\n---- TIENDA: %s ----\n", stores[s][2]);

        DBConfig node;
        node.host = stores[s][1];
        node.user = mainUser;
        node.passwd = mainPasswd;
        node.db = stores[s][2];
        MYSQL *connNode = initConnection(node);

        if(connNode == NULL) {
            fprintf(stdout, "(no se pudo conectar con esta tienda)\n");
            continue;
        }

        const char *params[] = { table };
        std::vector<char **> cols;

        // Recupero el nombre de las columnas
        if(queryRows(connNode, "SELECT COLUMN_NAME FROM information_schema.COLUMNS "
                                "WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = ? ORDER BY ORDINAL_POSITION",
                    params, 1, 1, cols, err) != 0) {
            fprintf(stdout, "Error: %s\n", err.c_str());
            mysql_close(connNode);
            continue;
        }

        if(cols.empty()) {
            fprintf(stdout, "(la tabla no existe)\n");
            mysql_close(connNode);
            continue;
        }

        int ncols = (int) cols.size();

        // 1. Al inicio los nombres de las columnas
        for(int i = 0; i < ncols; i++) {
            fprintf(stdout, "%s%s", i > 0 ? " | " : "", cols[i][0]);
        }

        fprintf(stdout, "\n----------------------------\n");

        for(int i = 0; i < ncols; i++) {
            freeRow(cols[i], 1);
        }

        // 2. Muestro los registros
        std::vector<char **> rows;

        // Recuperando registros de la tabla
        if(queryRows(connNode, selectSql.c_str(), NULL, 0, ncols, rows, err) != 0) {
            fprintf(stdout, "Error: %s\n", err.c_str());
            mysql_close(connNode);
            continue;
        }

        if(rows.empty()) {
            fprintf(stdout, "(sin registros)\n");
        }

        // Imprimiendo
        for(size_t r = 0; r < rows.size(); r++) {
            for(int i = 0; i < ncols; i++) {
                fprintf(stdout, "%s%s", i > 0 ? " | " : "", rows[r][i]);
            }

            fprintf(stdout, "\n");
            freeRow(rows[r], ncols);
        }

        mysql_close(connNode);
    }

    for(size_t s = 0; s < stores.size(); s++) {
        freeRow(stores[s], 3);
    }
}

// Lista todos los clientes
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

int rfcExistsAnywhere(MYSQL *conn, const char *rfc, std::string &foundIn, std::string &err) {
    std::vector<char **> stores;

    if(queryRows(conn, "SELECT host, db_name FROM store", NULL, 0, 2, stores, err) != 0) {
        return 2;
    }

    int result = 0;

    for(size_t i = 0; i < stores.size() && result == 0; i++) {
        DBConfig cfg;
        cfg.host   = stores[i][0];
        cfg.user   = mainUser;
        cfg.passwd = mainPasswd;
        cfg.db     = stores[i][1];

        MYSQL *node = initConnection(cfg);

        if(node == NULL) {
            err = std::string("No se pudo verificar el RFC en la tienda ") + stores[i][1] + ".";
            result = 2;
        } else {
            const char *params[1] = { rfc };
            char **row = NULL;

            if(queryRow(node, "SELECT rfc FROM client WHERE rfc = ?", params, 1, 1, &row, err) != 0) {
                result = 2;
            } else if(row != NULL) {
                foundIn = stores[i][1];
                freeRow(row, 1);
                result = 1;
            }

            mysql_close(node);
        }
    }

    for(size_t i = 0; i < stores.size(); i++) {
        freeRow(stores[i], 2);
    }

    return result;
}

void listTables(MYSQL *conn) {
    std::string err;
    std::vector<char **> stores;

    if(queryRows(conn, "SELECT host, db_name FROM store ORDER BY db_name", NULL, 0, 2, stores, err) != 0) {
        finish_with_message(err.c_str());
        return;
    }

    for(size_t i = 0; i < stores.size(); i++) {
        DBConfig cfg;
        cfg.host   = stores[i][0];
        cfg.user   = mainUser;
        cfg.passwd = mainPasswd;
        cfg.db     = stores[i][1];

        fprintf(stdout, "Tienda %s:\n", stores[i][1]);

        MYSQL *node = initConnection(cfg);

        if(node == NULL) {
            fprintf(stdout, "  (no se pudo conectar)\n\n");
            continue;
        }

        const char *params[] = { stores[i][1] };
        std::vector<char **> tables;

        if(queryRows(node,
                    "SELECT table_name FROM information_schema.tables \
                    WHERE table_schema = ? ORDER BY table_name",
                    params, 1, 1, tables, err) != 0) {
            fprintf(stdout, "  (error: %s)\n\n", err.c_str());
        } else {
            int shown = 0;

            for(size_t k = 0; k < tables.size(); k++) {
                if(!reservedTable(tables[k][0])) {
                    fprintf(stdout, "  - %s\n", tables[k][0]);
                    shown++;
                }

                freeRow(tables[k], 1);
            }

            if(shown == 0) fprintf(stdout, "  (sin tablas)\n");
            fprintf(stdout, "\n");
        }

        mysql_close(node);
    }

    for(size_t i = 0; i < stores.size(); i++) {
        freeRow(stores[i], 2);
    }
}

// Copia la estructura (sin datos) de las tablas de usuario de src a dst.
int copyStructure(MYSQL *src, MYSQL *dst, std::string &err) {
    std::vector<char **> tables;

    if(queryRows(src, "SELECT table_name FROM information_schema.tables \
                        WHERE table_schema = DATABASE() AND table_type = 'BASE TABLE' \
                        ORDER BY table_name", NULL, 0, 1, tables, err) != 0) {
        return 1;
    }

    std::vector<std::string> names;

    for(size_t i = 0; i < tables.size(); i++) {
        if(!reservedTable(tables[i][0])) names.push_back(tables[i][0]);
        freeRow(tables[i], 1);
    }

    // Las tablas pueden tener llaves foraneas entre si: se desactiva la revision en esta conexion
    if(mysql_query(dst, "SET FOREIGN_KEY_CHECKS = 0") != 0) {
        err = mysql_error(dst);
        return 1;
    }

    for(size_t i = 0; i < names.size(); i++) {
        std::string show = "SHOW CREATE TABLE " + quoteIdent(names[i].c_str());
        char **row = NULL;

        if(queryRow(src, show.c_str(), NULL, 0, 2, &row, err) != 0) {
            return 1;
        }

        if(row == NULL) {
            err = "No se pudo leer la estructura de la tabla " + names[i] + ".";
            return 1;
        }

        std::string create = row[1];   // row[0] = nombre, row[1] = el CREATE TABLE completo
        freeRow(row, 2);

        if(create.compare(0, 13, "CREATE TABLE ") != 0) {
            err = "Estructura inesperada en la tabla " + names[i] + ".";
            return 1;
        }

        create.insert(13, "IF NOT EXISTS ");

        if(mysql_query(dst, create.c_str()) != 0) {
            err = std::string("Tabla ") + names[i] + ": " + mysql_error(dst);
            return 1;
        }
    }

    return 0;
}