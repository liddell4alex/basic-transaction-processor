#include "ddbs.h"

#include <vector>
#include <cstdlib>
#include <string>
#include <cstring>

void clearScreen() {
    fprintf(stdout, "\033[2J\033[H");
    fflush(stdout);
}

// ddbs <actualHost> <actualDbName> <mainStoreHost> <mainStoreDbName>
int main(int argn, char* args[])
{    
    if(argn < 5) {
        fprintf(stderr, "Error: Faltan argumentos.\n");
        fprintf(stdout, "Uso: ddbs <actualHost> <actualDbName> <mainStoreHost> <mainStoreDbName>\n");
        return 1;
    }

    const char* actualHost     = args[1];
    const char* actualDatabase = args[2];

    const char* mainStoreHost = args[3];
    const char* mainStoreDB  = args[4];

    Client *c = NULL;

    DBConfig actualStore;
    actualStore.host   = actualHost;
    actualStore.user   = mainUser;
    actualStore.passwd = mainPasswd;
    actualStore.db     = actualDatabase;
    MYSQL *conn        = initConnection(actualStore);

    if(conn == NULL) {
        return 1;
    }

    // Antes de mostrar el menu, terminar las transacciones que hayan quedado a medias
    if(recoverTransactions(conn) > 0) {
        fprintf(stdout, "\nPresiona enter para continuar...");
        int ch; while ((ch = getchar()) != '\n' && ch != EOF);
    }

    while(1) {
        clearScreen();
        fprintf(stdout, "Bienvenido a la tienda %s\n\n", actualDatabase);

        fprintf(stdout, "Seleccione una opción: \n");
        fprintf(stdout, "1. Nuevo cliente\n");
        fprintf(stdout, "2. Actualizar datos del cliente\n");
        fprintf(stdout, "3. Buscar cliente\n");
        fprintf(stdout, "4. Nueva tabla distribuida\n");
        fprintf(stdout, "5. Nueva tienda\n");
        fprintf(stdout, "6. Agregar registro a una tabla\n");
        fprintf(stdout, "7. Ver registros de una tabla\n");
        fprintf(stdout, "8. Transferir cliente a otra tienda\n");
        fprintf(stdout, "9. Ver todas las tablas\n");
        fprintf(stdout, "0. Salir\n");
        fprintf(stdout, ">>> ");
        fflush(stdout);

        char line[32];
        if(fgets(line, sizeof(line), stdin) == NULL) {  // la entrada se cerró (EOF)
            mysql_close(conn);
            return 0;
        }

        char *end;
        long op = strtol(line, &end, 10);
        
        if(end == line) op = -1;    // No se escribió un num

        switch(op) {
            case 0: {
                fprintf(stdout, "Bye :D\n");
                mysql_close(conn);
                return 0;
            }

            case 1: {
                c = new Client;
                c->client = new char*[4];
                c->addr   = new char*[4];
                
                clearScreen();
                fprintf(stdout, "NUEVO CLIENTE\n\n");
                
                fprintf(stdout, "Introduzca el nombre del cliente ----------\n");
                fprintf(stdout, "Nombre: "); fflush(stdout);
                c->client[0] = new char[100];
                fgets(c->client[0], 100, stdin);
                c->client[0][strcspn(c->client[0], "\n")] = '\0';
                
                fprintf(stdout, "Apellido Paterno: "); fflush(stdout);
                c->client[1] = new char[50];
                fgets(c->client[1], 50, stdin);
                c->client[1][strcspn(c->client[1], "\n")] = '\0';
                
                fprintf(stdout, "Apellido Materno (si aplica): "); fflush(stdout);
                c->client[2] = new char[50];
                fgets(c->client[2], 50, stdin);
                c->client[2][strcspn(c->client[2], "\n")] = '\0';
                
                fprintf(stdout, "RFC: "); fflush(stdout);
                c->client[3] = new char[15];
                fgets(c->client[3], 15, stdin);
                c->client[3][strcspn(c->client[3], "\n")] = '\0';


                fprintf(stdout, "\nIntroduzca la dirección del cliente -------\n");
                fprintf(stdout, "Calle: "); fflush(stdout); 
                c->addr[0] = new char[200];
                fgets(c->addr[0], 200, stdin);
                c->addr[0][strcspn(c->addr[0], "\n")] = '\0';
                
                fprintf(stdout, "Número: "); fflush(stdout);
                c->addr[1] = new char[10];
                fgets(c->addr[1], 10, stdin);
                c->addr[1][strcspn(c->addr[1], "\n")] = '\0';
                
                fprintf(stdout, "Estado: "); fflush(stdout);
                c->addr[2] = new char[200];
                fgets(c->addr[2], 200, stdin);
                c->addr[2][strcspn(c->addr[2], "\n")] = '\0';
                
                fprintf(stdout, "Código Postal: "); fflush(stdout);
                c->addr[3] = new char[7];
                fgets(c->addr[3], 7, stdin);
                c->addr[3][strcspn(c->addr[3], "\n")] = '\0';
                
                newClient(c, conn);
                
                for(int i = 0; i < 4; i++) {
                    delete[] c->client[i];
                    delete[] c->addr[i];
                }
                delete[] c->client;
                delete[] c->addr;
                delete c;
                c = NULL;

                break;
            }

            case 2: {
                clearScreen();
                fprintf(stdout, "ACTUALIZANDO DATOS DEL CLIENTE\n\n");

                char rfc[15];
                fprintf(stdout, "Introduzca RFC: "); fflush(stdout);
                fgets(rfc, 15, stdin);
                rfc[strcspn(rfc, "\n")] = '\0';
                
                c = getClient(rfc, conn);

                if(c == NULL) break;

                fprintf(stdout, "\nDATOS ACTUALES DEL CLIENTE\n");
                fprintf(stdout, "\nNombre del cliente -------\n");
                fprintf(stdout, "Nombre: %s\nApellido Paterno: %s\nApellido Materno: %s\nRFC: %s", c->client[1], c->client[2], c->client[3], c->client[4]);
                fprintf(stdout, "\n\nDirección del cliente -------\n");
                fprintf(stdout, "Calle: %s\nNúmero: %s\nEstado: %s\nCódigo Postal: %s", c->addr[1], c->addr[2], c->addr[3], c->addr[4]);
                
                fprintf(stdout, "\n\nINTRODUCE LOS DATOS ACTUALIZADOS\n"); 
                fprintf(stdout, "\nIntroduzca el nombre del cliente -------\n");
                fprintf(stdout, "Nombre: "); fflush(stdout);
                delete[] c->client[1];  // Liberar memoria del nombre anterior
                c->client[1] = new char[100];
                fgets(c->client[1], 100, stdin);
                c->client[1][strcspn(c->client[1], "\n")] = '\0';
                
                fprintf(stdout, "Apellido Paterno: "); fflush(stdout);
                delete[] c->client[2];
                c->client[2] = new char[50];
                fgets(c->client[2], 50, stdin);
                c->client[2][strcspn(c->client[2], "\n")] = '\0';
                
                fprintf(stdout, "Apellido Materno (si aplica): "); fflush(stdout);
                delete[] c->client[3];
                c->client[3] = new char[50];
                fgets(c->client[3], 50, stdin);
                c->client[3][strcspn(c->client[3], "\n")] = '\0';


                fprintf(stdout, "\nIntroduzca la dirección del cliente -------\n");
                fprintf(stdout, "Calle: "); fflush(stdout);
                delete[] c->addr[1];
                c->addr[1] = new char[200];
                fgets(c->addr[1], 200, stdin);
                c->addr[1][strcspn(c->addr[1], "\n")] = '\0';
                
                fprintf(stdout, "Número: "); fflush(stdout);
                delete[] c->addr[2];
                c->addr[2] = new char[10];
                fgets(c->addr[2], 10, stdin);
                c->addr[2][strcspn(c->addr[2], "\n")] = '\0';
                
                fprintf(stdout, "Estado: "); fflush(stdout);
                delete[] c->addr[3];
                c->addr[3] = new char[200];
                fgets(c->addr[3], 200, stdin);
                c->addr[3][strcspn(c->addr[3], "\n")] = '\0';
                
                fprintf(stdout, "Código Postal: "); fflush(stdout);
                delete[] c->addr[4];
                c->addr[4] = new char[7];
                fgets(c->addr[4], 7, stdin);
                c->addr[4][strcspn(c->addr[4], "\n")] = '\0';

                updateClient(c, conn);
                
				for(int i = 0; i < 5; i++) {
                    delete[] c->client[i];
                }
                for(int i = 0; i < 6; i++) {
                    delete[] c->addr[i];
                }
                delete[] c->client;
                delete[] c->addr;
                delete c;
                c = NULL;

                break;
            }

            case 3: {
                clearScreen(); 
                fprintf(stdout, "BUSCAR CLIENTES\n\n");

                char yn;
                fprintf(stdout, "Mostrar todos los clientes y/n: ");
                fscanf(stdin, "%c", &yn); getchar();

                if(yn == 'y' || yn == '\n') {
                    showAllClients(conn);
                } else if(yn == 'n') {
                    searchClient(conn);
                } 
                    
                break;
            }

            case 4: {
                clearScreen();
                fprintf(stdout, "CREANDO NUEVA TABLA DISTRIBUIDA\n\n");

                char tname[100];
                char tcols[900];
                int failed;
                
                do {
                    fprintf(stdout, "Nombre de la tabla (enter vacío para cancelar): "); fflush(stdout);
                    fgets(tname, sizeof(tname), stdin);
                    tname[strcspn(tname, "\n")] = '\0';

                    if(tname[0] == '\0') break;

                    fprintf(stdout, "Columnas en formato SQL (ej: id INT, nombre VARCHAR(50)): "); fflush(stdout);
                    fgets(tcols, sizeof(tcols), stdin);
                    tcols[strcspn(tcols, "\n")] = '\0';

                    failed = newTable(tname, tcols, conn);
                } while(failed);    // Si falló algo lo vuelve a terminar
                
                if(tname[0] != '\0') {
                    fprintf(stdout, "\nNueva tabla creada correctamente\n");
                    fprintf(stdout, "Presiona enter para volver...");

                    int ch; while((ch = getchar()) != '\n' && ch != EOF);
                    getchar();
                }
                
                break;
            }

            case 5: {
                clearScreen();
                fprintf(stdout, "AGREGANDO NUEVA TIENDA A LA RED\n\n");
                
                char host[17];
                char db[100];
                
                fprintf(stdout, "IP de conexión a la base de datos: "); fflush(stdout);
                fgets(host, 17, stdin);
                host[strcspn(host, "\n")] = '\0';
                
                fprintf(stdout, "Nombre de la base de datos (sin espacios): "); fflush(stdout);
                fgets(db, 100, stdin);
                db[strcspn(db, "\n")] = '\0';

                newStore(host, db, mainStoreHost, mainStoreDB, conn);
                
                break;
            }

            case 6: {
                clearScreen();
                fprintf(stdout, "AGREGAR REGISTRO A UNA TABLA\n\n");

                char tname[100];
                std::string err;
                std::vector<char **> cols;

                fprintf(stdout, "Nombre de la tabla (enter vacío para cancelar): "); fflush(stdout);
                fgets(tname, sizeof(tname), stdin);
                tname[strcspn(tname, "\n")] = '\0';

                if(tname[0] == '\0') break;

                // Obtengo las columnas
                if(getColumns(conn, tname, cols, err) != 0) {
                    finish_with_message(err.c_str());
                    break;
                }

                if(cols.empty()) {
                    finish_with_message("La tabla no existe.");
                    break;
                }

                std::vector<std::string> names;
                std::vector<std::string> texts;
                std::vector<bool> isNull;

                fprintf(stdout, "\nIntroduzca los datos del nuevo registro\n");

                
                for(size_t i = 0; i < cols.size(); i++) {
                    bool nullable = strcmp(cols[i][1], "YES") == 0; // Si puede ser nulo
                    char line[500];

                    fprintf(stdout, "%s (%s)%s: ", cols[i][0], cols[i][2], nullable ? " [vacío = NULL]" : ""); fflush(stdout);
                    fgets(line, sizeof(line), stdin);
                    line[strcspn(line, "\n")] = '\0';

                    names.push_back(cols[i][0]);
                    texts.push_back(line);
                    isNull.push_back(nullable && line[0] == '\0');
                }

                std::vector<const char *> values;

                for(size_t i = 0; i < texts.size(); i++) {
                    values.push_back(isNull[i] ? NULL : texts[i].c_str());
                }

                // Limpio las columnas
                for(size_t i = 0; i < cols.size(); i++) {
                    freeRow(cols[i], 3);
                }

                // Intento agregar el registro
                if(insertRow(conn, tname, names, values, err) != 0) {
                    finish_with_message(err.c_str());
                    break;
                }

                fprintf(stdout, "\nRegistro agregado correctamente a %s\n", tname);
                fprintf(stdout, "Presiona enter para volver...");

                int ch; while ((ch = getchar()) != '\n' && ch != EOF);
                getchar();
                break;
            }

            case 7: {
                clearScreen();
                fprintf(stdout, "VER REGISTROS DE UNA TABLA\n\n");

                char tname[100];

                fprintf(stdout, "Nombre de la tabla (enter vacío para cancelar): "); fflush(stdout);
                fgets(tname, sizeof(tname), stdin);
                tname[strcspn(tname, "\n")] = '\0';

                if(tname[0] == '\0') break;

                listRows(conn, tname);

                fprintf(stdout, "\nPresiona enter para volver...");
                int ch; while ((ch = getchar()) != '\n' && ch != EOF);
                getchar();

                break;
            }

            case 8: {
                clearScreen();
                fprintf(stdout, "TRANSFERIR CLIENTE A OTRA TIENDA\n\n");

                std::string err;
                std::vector<char **> stores;

                if(queryRows(conn, "SELECT host, db_name FROM store ORDER BY store_id",
                                NULL, 0, 2, stores, err) != 0) {
                    finish_with_message(err.c_str());
                    break;
                }

                fprintf(stdout, "Tiendas de la red:\n");

                for(size_t i = 0; i < stores.size(); i++) {
                    fprintf(stdout, "  - %s%s\n", stores[i][1], strcmp(stores[i][1], actualDatabase) == 0 ? " (esta tienda)" : "");
                    freeRow(stores[i], 2);
                }

                char trfc[20];
                char dest[100];

                fprintf(stdout, "\nRFC del cliente a transferir (enter vacío para cancelar): "); fflush(stdout);
                fgets(trfc, sizeof(trfc), stdin);
                trfc[strcspn(trfc, "\n")] = '\0';

                if(trfc[0] == '\0') break;

                fprintf(stdout, "Tienda de destino: "); fflush(stdout);
                fgets(dest, sizeof(dest), stdin);
                dest[strcspn(dest, "\n")] = '\0';

                int rc = transferClient(conn, actualDatabase, dest, trfc, err);

                if(rc == 0) {
                    fprintf(stdout, "\nCliente %s transferido de %s a %s correctamente\n", trfc, actualDatabase, dest);
                    fprintf(stdout, "Presiona enter para volver...");

                    int ch; while ((ch = getchar()) != '\n' && ch != EOF);
                    getchar();
                } else if(rc == 1) {
                    finish_with_message(("Transferencia cancelada, no se modificó nada: " + err).c_str());
                } else {
                    finish_with_message(err.c_str());
                }

                break;
            }

            case 9: {
                clearScreen();
                fprintf(stdout, "TABLAS DE CADA TIENDA\n\n");

                listTables(conn);

                fprintf(stdout, "Presiona enter para volver...");
    
                int ch; while ((ch = getchar()) != '\n' && ch != EOF);
                getchar();
                break;
            }

            default: {
                clearScreen();
                pauseEnter("Opcion no valida. Presiona enter para volver...");
                
                break;
            }
        }
    }
    

    mysql_close(conn);

    return 0;
}
