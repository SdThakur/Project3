#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/random.h>
#include <linux/string.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/version.h>
#include <linux/ctype.h>

#define DEVICE_NAME "fourinarow"
#define CLASS_NAME "fourinarow"
#define BOARD_SIZE 8
#define MAX_RESPONSE_SIZE 256
#define MAX_CMD_LEN 128

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Satya Thakur");
MODULE_DESCRIPTION("Connect Four Game Linux Kernel Module");
MODULE_VERSION("1.1");

// Device variables
static dev_t dev_num;
static struct class *fourinarow_class = NULL;
static struct device *fourinarow_device = NULL;
static struct cdev fourinarow_cdev;

// Game state structure
typedef struct {
    char board[BOARD_SIZE][BOARD_SIZE];
    char current_player;
    char user_color;
    int game_active;
    char response[MAX_RESPONSE_SIZE];
    int response_len;
    struct mutex lock;
} game_state_t;

static game_state_t game_state;

// Device node callback to automatically set 0666 permissions on /dev/fourinarow
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 2, 0)
static char *fourinarow_devnode(const struct device *dev, umode_t *mode)
#else
static char *fourinarow_devnode(struct device *dev, umode_t *mode)
#endif
{
    if (mode)
        *mode = 0666;
    return NULL;
}

static int device_open(struct inode *, struct file *);
static int device_release(struct inode *, struct file *);
static ssize_t device_read(struct file *, char __user *, size_t, loff_t *);
static ssize_t device_write(struct file *, const char __user *, size_t, loff_t *);

// File operations structure
static struct file_operations fops = {
    .owner = THIS_MODULE,
    .open = device_open,
    .read = device_read,
    .write = device_write,
    .release = device_release,
};

/// Set response string and update length (Must be called with lock held)
static void set_response_locked(const char *msg) {
    snprintf(game_state.response, MAX_RESPONSE_SIZE, "%s", msg);
    game_state.response_len = strlen(game_state.response);
}

/// Initialize board to empty cells (Must be called with lock held)
static void init_board_locked(void) {
    int i, j;
    for (i = 0; i < BOARD_SIZE; i++) {
        for (j = 0; j < BOARD_SIZE; j++) {
            game_state.board[i][j] = '0';
        }
    }
}

/// Reset the game state (Must be called with lock held)
static void reset_game_locked(char user_color) {
    init_board_locked();
    game_state.game_active = 1;
    game_state.user_color = user_color;
    game_state.current_player = 'Y'; // Yellow always goes first
    set_response_locked("OK\n");
}

/// Check if the column character is valid (A-H or a-h)
static int is_valid_column(char col) {
    return (col >= 'A' && col <= 'H') || (col >= 'a' && col <= 'h');
}

/// Convert column character to index (0-7)
static int column_to_index(char col) {
    if (col >= 'a' && col <= 'h') {
        return col - 'a';
    }
    return col - 'A';
}

/// Find lowest empty row in the given column (Must be called with lock held)
static int find_empty_row_locked(int col) {
    int row;
    for (row = 0; row < BOARD_SIZE; row++) {
        if (game_state.board[row][col] == '0') {
            return row;
        }
    }
    return -1;
}

/// Check if the board is completely full (Must be called with lock held)
static int is_board_full_locked(void) {
    int col;
    for (col = 0; col < BOARD_SIZE; col++) {
        if (game_state.board[BOARD_SIZE - 1][col] == '0') {
            return 0;
        }
    }
    return 1;
}

/// Check if the specified move results in a 4-in-a-row win (Must be called with lock held)
static int check_win_locked(int row, int col, char player) {
    int directions[4][2] = {{0, 1}, {1, 0}, {1, 1}, {1, -1}};
    int i, j, k, count;
    int new_row, new_col;

    for (i = 0; i < 4; i++) {
        count = 1;
        
        for (j = 1; j < 4; j++) {
            new_row = row + j * directions[i][0];
            new_col = col + j * directions[i][1];
            
            if (new_row < 0 || new_row >= BOARD_SIZE || 
                new_col < 0 || new_col >= BOARD_SIZE || 
                game_state.board[new_row][new_col] != player) {
                break;
            }
            count++;
        }
        
        for (k = 1; k < 4; k++) {
            new_row = row - k * directions[i][0];
            new_col = col - k * directions[i][1];
            
            if (new_row < 0 || new_row >= BOARD_SIZE || 
                new_col < 0 || new_col >= BOARD_SIZE || 
                game_state.board[new_row][new_col] != player) {
                break;
            }
            count++;
        }
        
        if (count >= 4) {
            return 1;
        }
    }
    return 0;
}

/// Process the move: returns -1 if full, 1 if win, 2 if tie, 0 if successful (Must be called with lock held)
static int process_move_locked(int col, char player) {
    int row = find_empty_row_locked(col);
    if (row == -1) {
        return -1;
    }
    
    game_state.board[row][col] = player;
    
    if (check_win_locked(row, col, player)) {
        return 1;
    }
    
    if (is_board_full_locked()) {
        return 2;
    }
    
    return 0;
}

/// Handle the "DROPC" command (Must be called with lock held)
static void handle_dropc_locked(char col) {
    int col_index, result;
    
    if (!game_state.game_active) {
        set_response_locked("NOGAME\n");
        return;
    }
    
    if (game_state.current_player != game_state.user_color) {
        set_response_locked("OOT\n");
        return;
    }
    
    if (!is_valid_column(col)) {
        set_response_locked("INVALID\n");
        return;
    }
    
    col_index = column_to_index(col);
    result = process_move_locked(col_index, game_state.current_player);
    
    switch (result) {
        case -1:
            // Column is full
            set_response_locked("FULL\n");
            break;
        case 0:
            // Move successful
            set_response_locked("OK\n");
            game_state.current_player = (game_state.current_player == 'Y') ? 'R' : 'Y';
            break;
        case 1:
            // Player wins
            set_response_locked("WIN\n");
            game_state.game_active = 0;
            break;
        case 2:
            // Tie
            set_response_locked("TIE\n");
            game_state.game_active = 0;
            break;
        default:
            set_response_locked("ERROR\n");
    }
}

/// Handle the "CTURN" command (Must be called with lock held)
static void handle_cturn_locked(void) {
    int valid_cols[BOARD_SIZE];
    int num_valid = 0;
    int col;
    unsigned int rand_val;
    int result;
    
    // Check if the game is active
    if (!game_state.game_active) {
        set_response_locked("NOGAME\n");
        return;
    }
    
    // Check if it's the computer's turn
    if (game_state.current_player == game_state.user_color) {
        set_response_locked("OOT\n");
        return;
    }
    
    for (col = 0; col < BOARD_SIZE; col++) {
        if (find_empty_row_locked(col) != -1) {
            valid_cols[num_valid++] = col;
        }
    }
    
    if (num_valid == 0) {
        set_response_locked("TIE\n");
        game_state.game_active = 0;
        return;
    }
    
    get_random_bytes(&rand_val, sizeof(rand_val));
    col = valid_cols[rand_val % num_valid];
    
    result = process_move_locked(col, game_state.current_player);
    
    switch (result) {
        case 0:
            // Move successful
            set_response_locked("OK\n");
            game_state.current_player = (game_state.current_player == 'Y') ? 'R' : 'Y';
            break;
        case 1:
            // Computer wins -> User loses
            set_response_locked("LOSE\n");
            game_state.game_active = 0;
            break;
        case 2:
            // Tie
            set_response_locked("TIE\n");
            game_state.game_active = 0;
            break;
        default:
            set_response_locked("ERROR\n");
    }
}

/// Handle the "BOARD" command (Must be called with lock held)
static void handle_board_locked(void) {
    int i, j;
    char *ptr = game_state.response;
    
    // Print board top to bottom (row 7 down to row 0)
    for (i = BOARD_SIZE - 1; i >= 0; i--) {
        for (j = 0; j < BOARD_SIZE; j++) {
            *ptr++ = game_state.board[i][j];
        }
        *ptr++ = '\n';
    }
    *ptr = '\0';
    game_state.response_len = ptr - game_state.response;
}

/// Helper to trim leading and trailing whitespace
static char *trim_whitespace(char *str) {
    char *end;
    
    while (isspace((unsigned char)*str))
        str++;
        
    if (*str == 0)
        return str;
        
    end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end))
        end--;
        
    end[1] = '\0';
    return str;
}

/// Execute command based on sanitized input string
static void execute_command(char *cmd) {
    char *trimmed = trim_whitespace(cmd);
    
    mutex_lock(&game_state.lock);
    
    if (strncmp(trimmed, "RESET", 5) == 0) {
        if (trimmed[5] == ' ' || trimmed[5] == '\t') {
            char *arg = trim_whitespace(trimmed + 5);
            if (strlen(arg) == 1 && (arg[0] == 'Y' || arg[0] == 'y')) {
                reset_game_locked('Y');
            } else if (strlen(arg) == 1 && (arg[0] == 'R' || arg[0] == 'r')) {
                reset_game_locked('R');
            } else {
                set_response_locked("INVALID\n");
            }
        } else {
            set_response_locked("INVALID\n");
        }
    } 
    else if (strcmp(trimmed, "BOARD") == 0) {
        handle_board_locked();
    }
    else if (strncmp(trimmed, "DROPC", 5) == 0) {
        if (trimmed[5] == ' ' || trimmed[5] == '\t') {
            char *arg = trim_whitespace(trimmed + 5);
            if (strlen(arg) == 1 && is_valid_column(arg[0])) {
                handle_dropc_locked(arg[0]);
            } else {
                set_response_locked("INVALID\n");
            }
        } else {
            set_response_locked("INVALID\n");
        }
    }
    else if (strcmp(trimmed, "CTURN") == 0) {
        handle_cturn_locked();
    }
    else {
        set_response_locked("UNKNOWN\n");
    }
    
    mutex_unlock(&game_state.lock);
}

static int device_open(struct inode *inode, struct file *file) {
    return 0;
}

static int device_release(struct inode *inode, struct file *file) {
    return 0;
}

/// Read from the device
static ssize_t device_read(struct file *filp, char __user *buffer, size_t length, loff_t *offset) {
    ssize_t bytes_read = 0;
    
    if (!buffer || length == 0)
        return 0;
    
    mutex_lock(&game_state.lock);
    
    if (*offset >= game_state.response_len) {
        mutex_unlock(&game_state.lock);
        return 0;
    }
    
    bytes_read = min(length, (size_t)(game_state.response_len - *offset));
    if (copy_to_user(buffer, game_state.response + *offset, bytes_read)) {
        mutex_unlock(&game_state.lock);
        return -EFAULT;
    }
    
    *offset += bytes_read;
    mutex_unlock(&game_state.lock);
    return bytes_read;
}

/// Write to the device
static ssize_t device_write(struct file *filp, const char __user *buffer, size_t length, loff_t *offset) {
    char cmd[MAX_CMD_LEN + 1];
    
    if (length == 0 || length > MAX_CMD_LEN)
        return -EINVAL;
        
    if (copy_from_user(cmd, buffer, length))
        return -EFAULT;
        
    cmd[length] = '\0';
    
    execute_command(cmd);
    
    return length;
}

static int __init fourinarow_init(void) {
    int retval;
    
    pr_info("fourinarow: Initializing Connect Four kernel module...\n");
    
    mutex_init(&game_state.lock);
    mutex_lock(&game_state.lock);
    init_board_locked();
    game_state.game_active = 0;
    game_state.response[0] = '\0';
    game_state.response_len = 0;
    mutex_unlock(&game_state.lock);
    
    // Allocate major/minor numbers dynamically
    retval = alloc_chrdev_region(&dev_num, 0, 1, DEVICE_NAME);
    if (retval < 0) {
        pr_err("fourinarow: Failed to allocate device number (error %d)\n", retval);
        return retval;
    }
    
    // Initialize and add cdev
    cdev_init(&fourinarow_cdev, &fops);
    fourinarow_cdev.owner = THIS_MODULE;
    retval = cdev_add(&fourinarow_cdev, dev_num, 1);
    if (retval < 0) {
        pr_err("fourinarow: Failed to add cdev (error %d)\n", retval);
        goto err_unregister_chrdev;
    }
    
    // Create class with version compatibility check
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
    fourinarow_class = class_create(CLASS_NAME);
#else
    fourinarow_class = class_create(THIS_MODULE, CLASS_NAME);
#endif
    if (IS_ERR(fourinarow_class)) {
        pr_err("fourinarow: Failed to create class\n");
        retval = PTR_ERR(fourinarow_class);
        goto err_cdev_del;
    }
    
    // Set devnode callback for automatic 0666 permissions
    fourinarow_class->devnode = fourinarow_devnode;
    
    // Create device node /dev/fourinarow
    fourinarow_device = device_create(fourinarow_class, NULL, dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(fourinarow_device)) {
        pr_err("fourinarow: Failed to create device\n");
        retval = PTR_ERR(fourinarow_device);
        goto err_class_destroy;
    }
    
    pr_info("fourinarow: Device /dev/%s registered successfully (Major: %d, Minor: %d)\n",
            DEVICE_NAME, MAJOR(dev_num), MINOR(dev_num));
    return 0;

err_class_destroy:
    class_destroy(fourinarow_class);
err_cdev_del:
    cdev_del(&fourinarow_cdev);
err_unregister_chrdev:
    unregister_chrdev_region(dev_num, 1);
    return retval;
}

static void __exit fourinarow_exit(void) {
    device_destroy(fourinarow_class, dev_num);
    class_destroy(fourinarow_class);
    cdev_del(&fourinarow_cdev);
    unregister_chrdev_region(dev_num, 1);
    pr_info("fourinarow: Module unloaded successfully\n");
}

module_init(fourinarow_init);
module_exit(fourinarow_exit);
