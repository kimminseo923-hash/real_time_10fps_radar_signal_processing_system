#include "radar_tcp.h"
#include "radar_udp.h"

#include "lwip/tcp.h"
#include "lwip/inet.h"
#include "lwip/pbuf.h"

#include "xil_printf.h"

#include <string.h>


static struct tcp_pcb *c_pcb = NULL;

static volatile u8 tcp_connected_flag = 0U;
static volatile u8 mode4_ready_flag   = 0U;


/*
 * Radar response는 TCP stream이므로
 * 여러 segment에 나뉘어 올 가능성도 고려
 */
#define TCP_RX_BUF_SIZE 64U

static char tcp_rx_buf[TCP_RX_BUF_SIZE];
static u16  tcp_rx_len = 0U;


/*
 * Radar Mode 4 command
 */
static const char mode4_cmd[] = "03WI 4\r\n";


/* =========================================================
 * Explicit close
 * ========================================================= */

static void radar_tcp_close(struct tcp_pcb *pcb)
{
    err_t err;

    if (pcb == NULL)
        return;


    tcp_recv(pcb, NULL);
    tcp_sent(pcb, NULL);
    tcp_err(pcb, NULL);


    err = tcp_close(pcb);

    if (err != ERR_OK)
    {
        tcp_abort(pcb);
    }


    if (pcb == c_pcb)
    {
        c_pcb = NULL;
    }

    tcp_connected_flag = 0U;
    mode4_ready_flag   = 0U;
}


/* =========================================================
 * TCP error callback
 *
 * 주의:
 * err callback이 호출됐을 때 PCB는 lwIP에서 이미
 * 해제된 상태일 수 있으므로 c_pcb를 다시 tcp_close()
 * 하지 않는다.
 * ========================================================= */

static void radar_tcp_err(
    void *arg,
    err_t err)
{
    LWIP_UNUSED_ARG(arg);

    c_pcb = NULL;

    tcp_connected_flag = 0U;
    mode4_ready_flag   = 0U;

    tcp_rx_len = 0U;


    xil_printf(
        "Radar TCP error: %d\r\n",
        err
    );
}


/* =========================================================
 * Radar response
 * ========================================================= */

static err_t radar_tcp_recv(
    void *arg,
    struct tcp_pcb *tpcb,
    struct pbuf *p,
    err_t err)
{
    u16 copy_len;

    LWIP_UNUSED_ARG(arg);


    /*
     * Radar가 TCP를 닫음
     */
    if (p == NULL)
    {
        xil_printf(
            "Radar TCP disconnected\r\n"
        );

        radar_tcp_close(tpcb);

        return ERR_OK;
    }


    if (err != ERR_OK)
    {
        pbuf_free(p);

        return err;
    }


    /*
     * TCP receive window 갱신
     */
    tcp_recved(
        tpcb,
        p->tot_len
    );


    /*
     * response를 작은 buffer에 누적
     */
    copy_len = p->tot_len;


    if (copy_len >
        (TCP_RX_BUF_SIZE - 1U - tcp_rx_len))
    {
        copy_len =
            TCP_RX_BUF_SIZE - 1U - tcp_rx_len;
    }


    if (copy_len > 0U)
    {
        pbuf_copy_partial(
            p,
            &tcp_rx_buf[tcp_rx_len],
            copy_len,
            0U
        );


        tcp_rx_len += copy_len;

        tcp_rx_buf[tcp_rx_len] = '\0';
    }


    pbuf_free(p);


    /*
     * Radar Mode 4 응답 확인
     */
    if (strstr(
            tcp_rx_buf,
            "03RI 4") != NULL)
    {
        if (!mode4_ready_flag)
        {
            mode4_ready_flag = 1U;

            xil_printf(
                "Radar Mode 4 ready\r\n"
            );
        }
    }


    return ERR_OK;
}


/* =========================================================
 * TCP connected callback
 * ========================================================= */

static err_t radar_tcp_connected_cb(void *arg, struct tcp_pcb *tpcb, err_t err)
{
    err_t ret;

    LWIP_UNUSED_ARG(arg);


    if (err != ERR_OK)
    {
        xil_printf(
            "Radar TCP connect error: %d\r\n",
            err
        );

        return err;
    }


    c_pcb = tpcb;

    tcp_connected_flag = 1U;
    mode4_ready_flag   = 0U;

    tcp_rx_len = 0U;


    /*
     * callbacks
     */
    tcp_arg(
        c_pcb,
        NULL
    );

    tcp_recv(
        c_pcb,
        radar_tcp_recv
    );

    tcp_err(
        c_pcb,
        radar_tcp_err
    );


    xil_printf(
        "Radar TCP connected\r\n"
    );


    /*
     * Mode 4 command
     */
    ret = tcp_write(c_pcb, mode4_cmd, sizeof(mode4_cmd) - 1U, TCP_WRITE_FLAG_COPY);


    if (ret != ERR_OK)
    {
        xil_printf("Radar tcp_write error: %d\r\n", ret);

        return ret;
    }


    ret = tcp_output(c_pcb);


    if (ret != ERR_OK)
    {
        xil_printf( "Radar tcp_output error: %d\r\n", ret);

        return ret;
    }


    xil_printf("Radar command sent: 03WI 4\\r\\n\r\n");


    /*
     * 연결은 닫지 않는다.
     */
    return ERR_OK;
}


/* =========================================================
 * Start Radar TCP client
 * ========================================================= */

err_t radar_tcp_start(void)
{
    ip_addr_t radar_ip;
    struct tcp_pcb *pcb;
    err_t err;


    if (!inet_aton(RADAR_IP_ADDRESS, &radar_ip))
    {
        xil_printf("Invalid Radar IP\r\n");

        return ERR_ARG;
    }


    pcb = tcp_new_ip_type(IPADDR_TYPE_V4);


    if (pcb == NULL)
    {
        xil_printf("Radar TCP PCB create failed\r\n");

        return ERR_MEM;
    }


    /*
     * connect 중 발생하는 error도 받아야 하므로
     * connect 전에 설정
     */
    tcp_err( pcb, radar_tcp_err);


    err = tcp_connect( pcb, &radar_ip, RADAR_TCP_PORT, radar_tcp_connected_cb);


    if (err != ERR_OK)
    {
        xil_printf("Radar tcp_connect error: %d\r\n",err );


        tcp_abort(pcb);


        return err;
    }


    xil_printf("Connecting Radar %s:%d\r\n", RADAR_IP_ADDRESS, RADAR_TCP_PORT);


    return ERR_OK;
}


int radar_tcp_connected(void)
{
    return tcp_connected_flag;
}


int radar_mode4_ready(void)
{
    return mode4_ready_flag;
}
