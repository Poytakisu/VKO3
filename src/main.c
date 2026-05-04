//Ykkönen ja läpi kelpaisi


#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/uart.h>
#include <string.h>
#include <stdlib.h>

/****************************
 * Remember to add line:
 * CONFIG_HEAP_MEM_POOL_SIZE=1024
 * to prj.conf
 ****************************/

 // Led pin configurations
static const struct gpio_dt_spec red = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec green = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec yellow = GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);

// Thread initializations
#define STACKSIZE 500
#define PRIORITY 5
static void red_led_task(void *, void *, void*);
static void yellow_led_task(void *, void *, void *);
static void green_led_task(void *, void *, void *);
static void uart_task(void *, void *, void *);
static void dispatcher_task(void *, void *, void *);

K_THREAD_DEFINE(red_thread,STACKSIZE,red_led_task,NULL,NULL,NULL,PRIORITY,0,0);
K_THREAD_DEFINE(yellow_thread,STACKSIZE,yellow_led_task,NULL,NULL,NULL,PRIORITY,0,0);
K_THREAD_DEFINE(green_thread,STACKSIZE,green_led_task,NULL,NULL,NULL,PRIORITY,0,0);
K_THREAD_DEFINE(uart_thread,STACKSIZE,uart_task,NULL,NULL,NULL,PRIORITY,0,0);
K_THREAD_DEFINE(dispatcher_thread,STACKSIZE,dispatcher_task,NULL,NULL,NULL,PRIORITY,0,0);

// UART initialization
#define UART_DEVICE_NODE DT_CHOSEN(zephyr_shell_uart)
static const struct device *const uart_dev = DEVICE_DT_GET(UART_DEVICE_NODE);

// Create dispatcher FIFO buffer
K_FIFO_DEFINE(dispatcher_fifo);

// FIFO dispatcher data type
struct data_t {
	/*************************
	// Add fifo_reserved below
	*************************/
	void *fifo_reserved;
	char msg[20];
};

// Condition Variables for each light task
K_MUTEX_DEFINE(red_mutex);
K_CONDVAR_DEFINE(red_signal);
K_MUTEX_DEFINE(green_mutex);
K_CONDVAR_DEFINE(green_signal);
K_MUTEX_DEFINE(yellow_mutex);
K_CONDVAR_DEFINE(yellow_signal);

// Release signal for dispatcher
K_MUTEX_DEFINE(release_mutex);
K_CONDVAR_DEFINE(release_signal);

/********************
 * init UART
 */
int init_uart(void) {
	// UART initialization
	if (!device_is_ready(uart_dev)) {
		return 1;
	} 
	return 0;
}
// Initialize leds
int  init_led() {

	// Red led pin initialization
	int ret = gpio_pin_configure_dt(&red, GPIO_OUTPUT_ACTIVE);
	if (ret < 0) {
		printk("Error: Red led configure failed\n");		
		return ret;
	}
	// set led off
	gpio_pin_set_dt(&red,0);

        // Yellow led pin initialization
        ret = gpio_pin_configure_dt(&yellow, GPIO_OUTPUT_ACTIVE);
        if (ret < 0) {
                printk("Error: Yellow led configure failed\n");		
                return ret;
        }
        // set led off
        gpio_pin_set_dt(&yellow,0);


	// Green led pin initialization
	ret = gpio_pin_configure_dt(&green, GPIO_OUTPUT_ACTIVE);
	if (ret < 0) {
		printk("Error: Green led configure failed\n");		
		return ret;
	}
	// set led off
	gpio_pin_set_dt(&green,0);

	printk("Led initialized ok\n");
	
	return 0;
}
/********************
 * Main task
 */
int main(void)
{
	int ret = init_uart();
	if (ret != 0) {
		printk("UART initialization failed!\n");
		return ret;
	}

	ret = init_led();
	if (ret != 0) {
		return ret;
	}

	// Allow threads to start before UART input arrives
	k_msleep(100);

	printk("Main initialized\n");

	return 0;
}

/********************
 * UART task
 */
static void uart_task(void *unused1, void *unused2, void *unused3)
{
	printk("UART task started\n");
	char rc = 0;
	char uart_msg[20];
	int uart_msg_cnt = 0;
	memset(uart_msg, 0, sizeof(uart_msg));

	while (true) {
		if (uart_poll_in(uart_dev, &rc) == 0) {
			if (rc != '\r' && rc != '\n') {
				if (uart_msg_cnt < (int)sizeof(uart_msg) - 1) {
					uart_msg[uart_msg_cnt++] = rc;
				}
			} else if (uart_msg_cnt > 0) {
				uart_msg[uart_msg_cnt] = '\0';
				printk("UART msg: %s\n", uart_msg);

				struct data_t *buf = k_malloc(sizeof(*buf));
				if (buf != NULL) {
					snprintf(buf->msg, sizeof(buf->msg), "%s", uart_msg);
					k_fifo_put(&dispatcher_fifo, buf);
					printk("FIFO enqueued: %s\n", buf->msg);
				}

				uart_msg_cnt = 0;
				memset(uart_msg, 0, sizeof(uart_msg));
			}
		}
		k_msleep(10);
	}
}

/********************
 * Dispatcher task
 */
static void dispatcher_task(void *unused1, void *unused2, void *unused3)
{
	printk("Dispatcher task started\n");
	while (true) {
		struct data_t *rec_item = k_fifo_get(&dispatcher_fifo, K_FOREVER);
		if (!rec_item) {
			continue;
		}

		printk("Dispatcher sequence: %s\n", rec_item->msg);
		for (int i = 0; rec_item->msg[i] != '\0'; i++) {
			char c = rec_item->msg[i];
			if (c == 'R' || c == 'r') {
				k_mutex_lock(&red_mutex, K_FOREVER);
				k_condvar_signal(&red_signal);
				k_mutex_unlock(&red_mutex);
			} else if (c == 'G' || c == 'g') {
				k_mutex_lock(&green_mutex, K_FOREVER);
				k_condvar_signal(&green_signal);
				k_mutex_unlock(&green_mutex);
			} else if (c == 'Y' || c == 'y') {
				k_mutex_lock(&yellow_mutex, K_FOREVER);
				k_condvar_signal(&yellow_signal);
				k_mutex_unlock(&yellow_mutex);
			} else {
				continue;
			}

			k_mutex_lock(&release_mutex, K_FOREVER);
			k_condvar_wait(&release_signal, &release_mutex, K_FOREVER);
			k_mutex_unlock(&release_mutex);
			printk("Dispatcher got release\n");
		}

		k_free(rec_item);
	}
}

// Task to handle red led
void red_led_task(void *, void *, void*) {
	printk("Red led thread started\n");
	while (true) {
		k_mutex_lock(&red_mutex, K_FOREVER);
		k_condvar_wait(&red_signal, &red_mutex, K_FOREVER);
		k_mutex_unlock(&red_mutex);

		gpio_pin_set_dt(&red, 1);
		printk("Red on\n");
		k_sleep(K_SECONDS(1));
		gpio_pin_set_dt(&red, 0);
		printk("Red off\n");

		k_mutex_lock(&release_mutex, K_FOREVER);
		k_condvar_signal(&release_signal);
		k_mutex_unlock(&release_mutex);
	}
}

void yellow_led_task(void *, void *, void*) {
	printk("Yellow led thread started\n");
	while (true) {
		k_mutex_lock(&yellow_mutex, K_FOREVER);
		k_condvar_wait(&yellow_signal, &yellow_mutex, K_FOREVER);
		k_mutex_unlock(&yellow_mutex);

		gpio_pin_set_dt(&red, 1);
		gpio_pin_set_dt(&green, 1);
		printk("Yellow on\n");
		k_sleep(K_SECONDS(1));
		gpio_pin_set_dt(&red, 0);
		gpio_pin_set_dt(&green, 0);
		printk("Yellow off\n");

		k_mutex_lock(&release_mutex, K_FOREVER);
		k_condvar_signal(&release_signal);
		k_mutex_unlock(&release_mutex);
	}
}

void green_led_task(void *, void *, void*) {
	printk("Green led thread started\n");
	while (true) {
		k_mutex_lock(&green_mutex, K_FOREVER);
		k_condvar_wait(&green_signal, &green_mutex, K_FOREVER);
		k_mutex_unlock(&green_mutex);

		gpio_pin_set_dt(&green, 1);
		printk("Green on\n");
		k_sleep(K_SECONDS(1));
		gpio_pin_set_dt(&green, 0);
		printk("Green off\n");

		k_mutex_lock(&release_mutex, K_FOREVER);
		k_condvar_signal(&release_signal);
		k_mutex_unlock(&release_mutex);
	}
}
