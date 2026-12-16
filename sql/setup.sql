-- ============================================================
--  Configuracion de UNA tienda (ddbs)
-- ============================================================
--
--  Uso (en la maquina donde vivira esa tienda):
--
--      sudo mysql --init-command="SET @store='morelia_store'" < sql/setup.sql
--
--  (o con contrasena de root:
--      mysql -u root -p --init-command="SET @store='morelia_store'" < sql/setup.sql)
--
--  Cambia 'morelia_store' por el nombre de la tienda que vas a crear.
--  Si quieres mas de una tienda en la misma maquina, ejecuta el comando otra vez
--  con otro nombre. Es seguro repetirlo: no borra nada ni duplica registros.
--
--  Que crea:
--    - La base de datos de la tienda con su estructura base (client, address, store).
--    - El usuario 'ddbs' sin contrasena (uso % porque es un prototipo, no para produccion),
--      con permisos solo sobre las bases de las tiendas que hayas creado.
--
--  No guarda ninguna IP: la red se arma desde el programa.
--    Al abrir el programa por primera vez, usa la opcion "Nueva tienda" del menu
--    para registrar cada tienda (tambien la tuya), escribiendo su IP y el nombre
--    de su base de datos.
--
--  Si las tiendas estan en maquinas distintas, abre el puerto 3306 (con firewalld):
--          sudo firewall-cmd --permanent --add-port=3306/tcp
--          sudo firewall-cmd --reload
-- ============================================================


-- El nombre se usa para armar sentencias SQL, asi que solo se aceptan letras, numeros y _.
-- Si no es valido (o falta definir @store) el script se detiene aqui con un error.
SET @q = IF(@store REGEXP '^[A-Za-z0-9_]+$',
            'DO 0',
            'SIGNAL SQLSTATE ''45000'' SET MESSAGE_TEXT = ''Define el nombre de la tienda con --init-command (solo letras, numeros y _)''');
PREPARE s FROM @q; EXECUTE s; DEALLOCATE PREPARE s;


-- Base de datos de la tienda
SET @q = CONCAT('CREATE DATABASE IF NOT EXISTS `', @store, '`');
PREPARE s FROM @q; EXECUTE s; DEALLOCATE PREPARE s;


-- Tabla de clientes
SET @q = CONCAT('CREATE TABLE IF NOT EXISTS `', @store, '`.client(
    client_id INT AUTO_INCREMENT UNIQUE,
    name      VARCHAR(100) NOT NULL,
    flname    VARCHAR(50) NOT NULL,
    mlname    VARCHAR(50) NOT NULL,
    rfc       CHAR(13) UNIQUE,

    PRIMARY KEY(rfc)
)');
PREPARE s FROM @q; EXECUTE s; DEALLOCATE PREPARE s;


-- Direccion de cada cliente
SET @q = CONCAT('CREATE TABLE IF NOT EXISTS `', @store, '`.address(
    address_id  INT UNIQUE AUTO_INCREMENT,
    street      VARCHAR(200) NOT NULL,
    house_num   VARCHAR(10) NOT NULL,
    state       VARCHAR(200) NOT NULL,
    postal_code CHAR(5) NOT NULL,
    client      CHAR(13) NOT NULL UNIQUE,

    FOREIGN KEY(client) REFERENCES `', @store, '`.client(rfc)
)');
PREPARE s FROM @q; EXECUTE s; DEALLOCATE PREPARE s;


-- Registro de nodos: la lista de tiendas de la red
SET @q = CONCAT('CREATE TABLE IF NOT EXISTS `', @store, '`.store(
    store_id INT UNIQUE AUTO_INCREMENT,
    host     VARCHAR(15),
    db_name  VARCHAR(100) UNIQUE
)');
PREPARE s FROM @q; EXECUTE s; DEALLOCATE PREPARE s;


-- Usuario del programa.
-- El _ en un nombre de base es comodin en GRANT, por eso se escapa (\_).
CREATE USER IF NOT EXISTS 'ddbs'@'%' IDENTIFIED BY '';

SET @q = CONCAT('GRANT SELECT, INSERT, UPDATE, DELETE, CREATE, DROP ON `',
                REPLACE(@store, '_', '\\_'), '`.* TO ''ddbs''@''%''');
PREPARE s FROM @q; EXECUTE s; DEALLOCATE PREPARE s;

FLUSH PRIVILEGES;