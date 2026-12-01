#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mysql.h>

#define MAX_NAME 101
#define MAX_PHONE 26
#define MAX_EMAIL 121
#define MAX_QUERY 256

typedef struct {
    const char *host;
    const char *user;
    const char *pass;
    const char *db;
    unsigned int port;
} DbConfig;

/**
 * Logs a MySQL connection error with context and returns false.
 */
static bool check_mysql_error(MYSQL *conn, const char *context) {
    if (!conn) {
        fprintf(stderr, "[MySQL Error: %s] Null connection handle\n", context);
        return false;
    }
    fprintf(stderr, "[MySQL Error: %s] %s\n", context, mysql_error(conn));
    return false;
}

/**
 * Logs a MySQL prepared-statement error with context and returns false.
 */
static bool check_stmt_error(MYSQL_STMT *stmt, const char *context) {
    if (!stmt) {
        fprintf(stderr, "[Statement Error: %s] Null statement handle\n", context);
        return false;
    }
    fprintf(stderr, "[Statement Error: %s] %s\n", context, mysql_stmt_error(stmt));
    return false;
}

/**
 * Loads database connection settings from environment variables with fallbacks.
 */
static DbConfig load_db_config(void) {
    DbConfig cfg;
    const char *env_host = getenv("DB_HOST");
    const char *env_user = getenv("DB_USER");
    const char *env_pass = getenv("DB_PASS");
    const char *env_db   = getenv("DB_NAME");
    const char *env_port = getenv("DB_PORT");

    cfg.host = (env_host && env_host[0] != '\0') ? env_host : "127.0.0.1";
    cfg.user = (env_user && env_user[0] != '\0') ? env_user : "root";
    cfg.pass = (env_pass != NULL) ? env_pass : "";
    cfg.db   = (env_db && env_db[0] != '\0') ? env_db : "address_book_db";
    cfg.port = (env_port && env_port[0] != '\0') ? (unsigned int)atoi(env_port) : 3306U;

    return cfg;
}

/**
 * Reads a single line of input from stdin and strips the trailing newline.
 */
static void read_line(const char *prompt, char *buffer, size_t size) {
    printf("%s", prompt);
    fflush(stdout);

    if (fgets(buffer, (int)size, stdin) != NULL) {
        size_t len = strlen(buffer);
        if (len > 0 && buffer[len - 1] == '\n') {
            buffer[len - 1] = '\0';
        }
    } else {
        buffer[0] = '\0';
    }
}

/**
 * Prompts the user for a contact and inserts it using a prepared statement.
 */
static void add_contact(MYSQL *conn) {
    char name[MAX_NAME];
    char phone[MAX_PHONE];
    char email[MAX_EMAIL];

    read_line("Enter name: ", name, sizeof(name));
    read_line("Enter phone: ", phone, sizeof(phone));
    read_line("Enter email: ", email, sizeof(email));

    const char *sql = "INSERT INTO contacts (name, phone, email) VALUES (?, ?, ?)";
    MYSQL_STMT *stmt = mysql_stmt_init(conn);
    if (!stmt) {
        check_stmt_error(stmt, "mysql_stmt_init (insert)");
        return;
    }

    if (mysql_stmt_prepare(stmt, sql, strlen(sql)) != 0) {
        check_stmt_error(stmt, "prepare insert");
        mysql_stmt_close(stmt);
        return;
    }

    MYSQL_BIND bind[3];
    memset(bind, 0, sizeof(bind));

    unsigned long name_len  = (unsigned long)strlen(name);
    unsigned long phone_len = (unsigned long)strlen(phone);
    unsigned long email_len = (unsigned long)strlen(email);

    bind[0].buffer_type   = MYSQL_TYPE_STRING;
    bind[0].buffer        = name;
    bind[0].buffer_length = sizeof(name);
    bind[0].length        = &name_len;

    bind[1].buffer_type   = MYSQL_TYPE_STRING;
    bind[1].buffer        = phone;
    bind[1].buffer_length = sizeof(phone);
    bind[1].length        = &phone_len;

    bind[2].buffer_type   = MYSQL_TYPE_STRING;
    bind[2].buffer        = email;
    bind[2].buffer_length = sizeof(email);
    bind[2].length        = &email_len;

    if (mysql_stmt_bind_param(stmt, bind) != 0) {
        check_stmt_error(stmt, "bind insert parameters");
        mysql_stmt_close(stmt);
        return;
    }

    if (mysql_stmt_execute(stmt) != 0) {
        check_stmt_error(stmt, "execute insert");
    } else {
        printf("Contact saved (ID: %llu).\n",
               (unsigned long long)mysql_stmt_insert_id(stmt));
    }

    mysql_stmt_close(stmt);
}

/**
 * Searches contacts by name or email using a parameterized LIKE query,
 * binds result columns, stores and fetches rows, and prints matches.
 */
static void search_contacts(MYSQL *conn) {
    char term[MAX_QUERY];
    read_line("Enter search term (name or email): ", term, sizeof(term));

    size_t term_len = strlen(term);
    size_t pattern_cap = term_len + 3; /* '%' + term + '%' + '\0' */
    char *pattern = malloc(pattern_cap);
    if (!pattern) {
        fprintf(stderr, "[Memory Error] Failed to allocate LIKE pattern buffer\n");
        return;
    }
    snprintf(pattern, pattern_cap, "%%%s%%", term);

    const char *sql =
        "SELECT id, name, phone, email FROM contacts "
        "WHERE name LIKE ? OR email LIKE ? ORDER BY id ASC";

    MYSQL_STMT *stmt = mysql_stmt_init(conn);
    if (!stmt) {
        check_stmt_error(stmt, "mysql_stmt_init (search)");
        free(pattern);
        return;
    }

    if (mysql_stmt_prepare(stmt, sql, strlen(sql)) != 0) {
        check_stmt_error(stmt, "prepare search");
        mysql_stmt_close(stmt);
        free(pattern);
        return;
    }

    MYSQL_BIND param_bind[2];
    memset(param_bind, 0, sizeof(param_bind));
    unsigned long pat_len = (unsigned long)strlen(pattern);

    param_bind[0].buffer_type   = MYSQL_TYPE_STRING;
    param_bind[0].buffer        = pattern;
    param_bind[0].buffer_length = (unsigned long)pattern_cap;
    param_bind[0].length        = &pat_len;

    param_bind[1].buffer_type   = MYSQL_TYPE_STRING;
    param_bind[1].buffer        = pattern;
    param_bind[1].buffer_length = (unsigned long)pattern_cap;
    param_bind[1].length        = &pat_len;

    if (mysql_stmt_bind_param(stmt, param_bind) != 0) {
        check_stmt_error(stmt, "bind search parameters");
        mysql_stmt_close(stmt);
        free(pattern);
        return;
    }

    int id = 0;
    char out_name[MAX_NAME]   = {0};
    char out_phone[MAX_PHONE] = {0};
    char out_email[MAX_EMAIL] = {0};
    unsigned long out_name_len  = 0;
    unsigned long out_phone_len = 0;
    unsigned long out_email_len = 0;

    MYSQL_BIND result_bind[4];
    memset(result_bind, 0, sizeof(result_bind));

    result_bind[0].buffer_type = MYSQL_TYPE_LONG;
    result_bind[0].buffer      = &id;

    result_bind[1].buffer_type   = MYSQL_TYPE_STRING;
    result_bind[1].buffer        = out_name;
    result_bind[1].buffer_length = sizeof(out_name);
    result_bind[1].length        = &out_name_len;

    result_bind[2].buffer_type   = MYSQL_TYPE_STRING;
    result_bind[2].buffer        = out_phone;
    result_bind[2].buffer_length = sizeof(out_phone);
    result_bind[2].length        = &out_phone_len;

    result_bind[3].buffer_type   = MYSQL_TYPE_STRING;
    result_bind[3].buffer        = out_email;
    result_bind[3].buffer_length = sizeof(out_email);
    result_bind[3].length        = &out_email_len;

    if (mysql_stmt_bind_result(stmt, result_bind) != 0) {
        check_stmt_error(stmt, "bind search results");
        mysql_stmt_close(stmt);
        free(pattern);
        return;
    }

    if (mysql_stmt_execute(stmt) != 0) {
        check_stmt_error(stmt, "execute search");
        mysql_stmt_close(stmt);
        free(pattern);
        return;
    }

    if (mysql_stmt_store_result(stmt) != 0) {
        check_stmt_error(stmt, "store search results");
        mysql_stmt_close(stmt);
        free(pattern);
        return;
    }

    printf("\n%-4s | %-20s | %-15s | %-25s\n", "ID", "Name", "Phone", "Email");
    printf("-----+----------------------+-----------------+--------------------------\n");

    int count = 0;
    while (mysql_stmt_fetch(stmt) == 0) {
        out_name[out_name_len < sizeof(out_name) ? out_name_len : sizeof(out_name) - 1] = '\0';
        out_phone[out_phone_len < sizeof(out_phone) ? out_phone_len : sizeof(out_phone) - 1] = '\0';
        out_email[out_email_len < sizeof(out_email) ? out_email_len : sizeof(out_email) - 1] = '\0';

        printf("%-4d | %-20s | %-15s | %-25s\n", id, out_name, out_phone, out_email);
        count++;
    }

    if (count == 0) {
        printf("No matching contacts found.\n");
    }
    printf("\n");

    mysql_stmt_free_result(stmt);
    mysql_stmt_close(stmt);
    free(pattern);
}

/**
 * Displays the CLI menu options.
 */
static void print_menu(void) {
    printf("\n--- Address Book CLI ---\n");
    printf("1. Add contact\n");
    printf("2. Search contacts\n");
    printf("3. Exit\n");
}

/**
 * Initializes MySQL, connects using environment config, runs the menu loop,
 * and cleans up resources on exit.
 */
int main(void) {
    if (mysql_library_init(0, NULL, NULL) != 0) {
        fprintf(stderr, "[Error] mysql_library_init() failed\n");
        return EXIT_FAILURE;
    }

    MYSQL *conn = mysql_init(NULL);
    if (!conn) {
        check_mysql_error(conn, "mysql_init");
        mysql_library_end();
        return EXIT_FAILURE;
    }

    DbConfig cfg = load_db_config();
    if (mysql_real_connect(conn, cfg.host, cfg.user, cfg.pass, cfg.db, cfg.port, NULL, 0) == NULL) {
        check_mysql_error(conn, "mysql_real_connect");
        mysql_close(conn);
        mysql_library_end();
        return EXIT_FAILURE;
    }

    printf("Connected to MySQL database '%s'.\n", cfg.db);

    char choice_buf[32];
    bool running = true;

    while (running) {
        print_menu();
        read_line("Select an option (1-3): ", choice_buf, sizeof(choice_buf));
        int choice = atoi(choice_buf);

        if (choice == 1) {
            add_contact(conn);
        } else if (choice == 2) {
            search_contacts(conn);
        } else if (choice == 3) {
            running = false;
        } else {
            printf("Invalid choice. Please enter 1, 2, or 3.\n");
        }
    }

    printf("Closing connection and exiting.\n");
    mysql_close(conn);
    mysql_library_end();
    return EXIT_SUCCESS;
}
