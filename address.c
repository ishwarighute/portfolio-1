#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mysql.h>

#define DB_HOST "127.0.0.1"
#define DB_USER "root"
#define DB_PASS "your_mysql_password"
#define DB_NAME "address_book_db"
#define DB_PORT 3306

#define MAX_NAME 101
#define MAX_PHONE 26
#define MAX_EMAIL 121
#define MAX_QUERY 201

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

static int read_int(const char *prompt) {
    char line[64];
    read_line(prompt, line, sizeof(line));
    return atoi(line);
}

static void print_stmt_error(MYSQL_STMT *stmt, const char *context) {
    fprintf(stderr, "[Error: %s] %s\n", context, mysql_stmt_error(stmt));
}

static void add_contact(MYSQL *conn) {
    char name[MAX_NAME], phone[MAX_PHONE], email[MAX_EMAIL];
    read_line("Enter name: ", name, sizeof(name));
    read_line("Enter phone: ", phone, sizeof(phone));
    read_line("Enter email: ", email, sizeof(email));

    const char *sql = "INSERT INTO contacts (name, phone, email) VALUES (?, ?, ?)";
    MYSQL_STMT *stmt = mysql_stmt_init(conn);
    if (!stmt) {
        fprintf(stderr, "mysql_stmt_init() failed\n");
        return;
    }

    if (mysql_stmt_prepare(stmt, sql, strlen(sql)) != 0) {
        print_stmt_error(stmt, "prepare insert");
        mysql_stmt_close(stmt);
        return;
    }

    MYSQL_BIND bind[3];
    memset(bind, 0, sizeof(bind));

    unsigned long name_len = (unsigned long)strlen(name);
    unsigned long phone_len = (unsigned long)strlen(phone);
    unsigned long email_len = (unsigned long)strlen(email);

    bind[0].buffer_type = MYSQL_TYPE_STRING;
    bind[0].buffer = name;
    bind[0].buffer_length = sizeof(name);
    bind[0].length = &name_len;

    bind[1].buffer_type = MYSQL_TYPE_STRING;
    bind[1].buffer = phone;
    bind[1].buffer_length = sizeof(phone);
    bind[1].length = &phone_len;

    bind[2].buffer_type = MYSQL_TYPE_STRING;
    bind[2].buffer = email;
    bind[2].buffer_length = sizeof(email);
    bind[2].length = &email_len;

    if (mysql_stmt_bind_param(stmt, bind) != 0) {
        print_stmt_error(stmt, "bind insert params");
        mysql_stmt_close(stmt);
        return;
    }

    if (mysql_stmt_execute(stmt) != 0) {
        print_stmt_error(stmt, "execute insert");
    } else {
        printf("Contact added successfully (ID: %llu).\n",
               (unsigned long long)mysql_stmt_insert_id(stmt));
    }

    mysql_stmt_close(stmt);
}

static void search_contacts(MYSQL *conn) {
    char term[MAX_QUERY];
    read_line("Search by name or email (exact/prefix or substring): ", term, sizeof(term));

    char pattern[MAX_QUERY + 2];
    snprintf(pattern, sizeof(pattern), "%%%s%%", term);

    const char *sql =
        "SELECT id, name, phone, email FROM contacts "
        "WHERE name LIKE ? OR email LIKE ? ORDER BY id ASC";

    MYSQL_STMT *stmt = mysql_stmt_init(conn);
    if (!stmt) {
        fprintf(stderr, "mysql_stmt_init() failed\n");
        return;
    }

    if (mysql_stmt_prepare(stmt, sql, strlen(sql)) != 0) {
        print_stmt_error(stmt, "prepare search");
        mysql_stmt_close(stmt);
        return;
    }

    MYSQL_BIND param_bind[2];
    memset(param_bind, 0, sizeof(param_bind));
    unsigned long pat_len = (unsigned long)strlen(pattern);

    param_bind[0].buffer_type = MYSQL_TYPE_STRING;
    param_bind[0].buffer = pattern;
    param_bind[0].buffer_length = sizeof(pattern);
    param_bind[0].length = &pat_len;

    param_bind[1].buffer_type = MYSQL_TYPE_STRING;
    param_bind[1].buffer = pattern;
    param_bind[1].buffer_length = sizeof(pattern);
    param_bind[1].length = &pat_len;

    if (mysql_stmt_bind_param(stmt, param_bind) != 0) {
        print_stmt_error(stmt, "bind search params");
        mysql_stmt_close(stmt);
        return;
    }

    if (mysql_stmt_execute(stmt) != 0) {
        print_stmt_error(stmt, "execute search");
        mysql_stmt_close(stmt);
        return;
    }

    int id = 0;
    char out_name[MAX_NAME] = {0};
    char out_phone[MAX_PHONE] = {0};
    char out_email[MAX_EMAIL] = {0};
    unsigned long out_name_len = 0, out_phone_len = 0, out_email_len = 0;

    MYSQL_BIND result_bind[4];
    memset(result_bind, 0, sizeof(result_bind));

    result_bind[0].buffer_type = MYSQL_TYPE_LONG;
    result_bind[0].buffer = &id;

    result_bind[1].buffer_type = MYSQL_TYPE_STRING;
    result_bind[1].buffer = out_name;
    result_bind[1].buffer_length = sizeof(out_name);
    result_bind[1].length = &out_name_len;

    result_bind[2].buffer_type = MYSQL_TYPE_STRING;
    result_bind[2].buffer = out_phone;
    result_bind[2].buffer_length = sizeof(out_phone);
    result_bind[2].length = &out_phone_len;

    result_bind[3].buffer_type = MYSQL_TYPE_STRING;
    result_bind[3].buffer = out_email;
    result_bind[3].buffer_length = sizeof(out_email);
    result_bind[3].length = &out_email_len;

    if (mysql_stmt_bind_result(stmt, result_bind) != 0) {
        print_stmt_error(stmt, "bind search results");
        mysql_stmt_close(stmt);
        return;
    }

    if (mysql_stmt_store_result(stmt) != 0) {
        print_stmt_error(stmt, "store search results");
        mysql_stmt_close(stmt);
        return;
    }

    printf("\n%-5s | %-22s | %-16s | %-28s\n", "ID", "Name", "Phone", "Email");
    printf("------+------------------------+------------------+-----------------------------\n");

    int found = 0;
    while (mysql_stmt_fetch(stmt) == 0) {
        out_name[out_name_len < sizeof(out_name) ? out_name_len : sizeof(out_name) - 1] = '\0';
        out_phone[out_phone_len < sizeof(out_phone) ? out_phone_len : sizeof(out_phone) - 1] = '\0';
        out_email[out_email_len < sizeof(out_email) ? out_email_len : sizeof(out_email) - 1] = '\0';
        printf("%-5d | %-22s | %-16s | %-28s\n", id, out_name, out_phone, out_email);
        found++;
    }

    if (found == 0) {
        printf("No matching contacts found.\n");
    }
    printf("\n");

    mysql_stmt_free_result(stmt);
    mysql_stmt_close(stmt);
}

static void update_contact(MYSQL *conn) {
    int id = read_int("Enter contact ID to update: ");
    char name[MAX_NAME], phone[MAX_PHONE], email[MAX_EMAIL];
    read_line("Enter new name: ", name, sizeof(name));
    read_line("Enter new phone: ", phone, sizeof(phone));
    read_line("Enter new email: ", email, sizeof(email));

    const char *sql =
        "UPDATE contacts SET name = ?, phone = ?, email = ? WHERE id = ?";

    MYSQL_STMT *stmt = mysql_stmt_init(conn);
    if (!stmt) {
        fprintf(stderr, "mysql_stmt_init() failed\n");
        return;
    }

    if (mysql_stmt_prepare(stmt, sql, strlen(sql)) != 0) {
        print_stmt_error(stmt, "prepare update");
        mysql_stmt_close(stmt);
        return;
    }

    MYSQL_BIND bind[4];
    memset(bind, 0, sizeof(bind));

    unsigned long name_len = (unsigned long)strlen(name);
    unsigned long phone_len = (unsigned long)strlen(phone);
    unsigned long email_len = (unsigned long)strlen(email);

    bind[0].buffer_type = MYSQL_TYPE_STRING;
    bind[0].buffer = name;
    bind[0].buffer_length = sizeof(name);
    bind[0].length = &name_len;

    bind[1].buffer_type = MYSQL_TYPE_STRING;
    bind[1].buffer = phone;
    bind[1].buffer_length = sizeof(phone);
    bind[1].length = &phone_len;

    bind[2].buffer_type = MYSQL_TYPE_STRING;
    bind[2].buffer = email;
    bind[2].buffer_length = sizeof(email);
    bind[2].length = &email_len;

    bind[3].buffer_type = MYSQL_TYPE_LONG;
    bind[3].buffer = &id;

    if (mysql_stmt_bind_param(stmt, bind) != 0) {
        print_stmt_error(stmt, "bind update params");
        mysql_stmt_close(stmt);
        return;
    }

    if (mysql_stmt_execute(stmt) != 0) {
        print_stmt_error(stmt, "execute update");
    } else {
        my_ulonglong affected = mysql_stmt_affected_rows(stmt);
        if (affected == 0) {
            printf("No contact found with ID %d.\n", id);
        } else {
            printf("Contact ID %d updated successfully.\n", id);
        }
    }

    mysql_stmt_close(stmt);
}

static void delete_contact(MYSQL *conn) {
    int id = read_int("Enter contact ID to delete: ");

    const char *sql = "DELETE FROM contacts WHERE id = ?";
    MYSQL_STMT *stmt = mysql_stmt_init(conn);
    if (!stmt) {
        fprintf(stderr, "mysql_stmt_init() failed\n");
        return;
    }

    if (mysql_stmt_prepare(stmt, sql, strlen(sql)) != 0) {
        print_stmt_error(stmt, "prepare delete");
        mysql_stmt_close(stmt);
        return;
    }

    MYSQL_BIND bind[1];
    memset(bind, 0, sizeof(bind));
    bind[0].buffer_type = MYSQL_TYPE_LONG;
    bind[0].buffer = &id;

    if (mysql_stmt_bind_param(stmt, bind) != 0) {
        print_stmt_error(stmt, "bind delete param");
        mysql_stmt_close(stmt);
        return;
    }

    if (mysql_stmt_execute(stmt) != 0) {
        print_stmt_error(stmt, "execute delete");
    } else {
        my_ulonglong affected = mysql_stmt_affected_rows(stmt);
        if (affected == 0) {
            printf("No contact found with ID %d.\n", id);
        } else {
            printf("Contact ID %d deleted.\n", id);
        }
    }

    mysql_stmt_close(stmt);
}

static void print_menu(void) {
    printf("\n=== MySQL Address Book CLI ===\n");
    printf("1. Add Contact\n");
    printf("2. Search Contacts\n");
    printf("3. Update Contact\n");
    printf("4. Delete Contact\n");
    printf("5. Exit\n");
}

int main(void) {
    if (mysql_library_init(0, NULL, NULL) != 0) {
        fprintf(stderr, "Failed to initialize MySQL client library.\n");
        return EXIT_FAILURE;
    }

    MYSQL *conn = mysql_init(NULL);
    if (!conn) {
        fprintf(stderr, "mysql_init() failed.\n");
        mysql_library_end();
        return EXIT_FAILURE;
    }

    if (mysql_real_connect(conn, DB_HOST, DB_USER, DB_PASS, DB_NAME, DB_PORT, NULL, 0) == NULL) {
        fprintf(stderr, "Connection failed: %s\n", mysql_error(conn));
        mysql_close(conn);
        mysql_library_end();
        return EXIT_FAILURE;
    }

    printf("Connected to MySQL database '%s'.\n", DB_NAME);

    int running = 1;
    while (running) {
        print_menu();
        int choice = read_int("Choose an option (1-5): ");

        switch (choice) {
            case 1:
                add_contact(conn);
                break;
            case 2:
                search_contacts(conn);
                break;
            case 3:
                update_contact(conn);
                break;
            case 4:
                delete_contact(conn);
                break;
            case 5:
                running = 0;
                break;
            default:
                printf("Invalid option. Please enter a number from 1 to 5.\n");
                break;
        }
    }

    printf("Cleaning up resources and exiting...\n");
    mysql_close(conn);
    mysql_library_end();
    return EXIT_SUCCESS;
}