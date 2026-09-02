#include "radar_udp.h"

#include "netif/xadapter.h"

#include "lwip/udp.h"
#include "lwip/pbuf.h"
#include "lwip/inet.h"

#include "xil_printf.h"
#include <lwip/opt.h>



#define RADAR_IQ_BASE        0x06000000U
#define RADAR_IQ_BYTES       1024U

static volatile u32 radar_rx_count = 0U;
/* =========================================================
 * UDP PCB
 * ========================================================= */

static struct udp_pcb *pcb;


/* =========================================================
 * Radar packet ring queue
 * ========================================================= */

static RadarPacket radar_queue[UDP_QUEUE_SIZE]__attribute__((aligned(64)));

static volatile u32 radar_wr = 0U;
static volatile u32 radar_rd = 0U;

static volatile u32 radar_queue_overflow = 0U;
u8 flag_first_frame = 0;
static int address_img;


/* =========================================================
 * Header
 * ========================================================= */

void print_app_header(void)
{
    xil_printf( "Radar UDP receiver\r\n");

    xil_printf("Zynq UDP port : %d\r\n", ZYNQ_UDP_PORT);

    xil_printf("Radar IP      : %s\r\n", RADAR_IP_ADDRESS);

    xil_printf("Radar TCP port: %d\r\n", RADAR_TCP_PORT);
}

/* =========================================================
 * UDP callback
 * ========================================================= */

static volatile u32 udp_callback_count = 0U;
static u8 line_first = 0U;
static FirstRadarFrame first_image;
static FirstRadarFrame *pointer_first_image = &first_image;

static u32 first_frame_seq = 0U;

static RadarPacket *dst;

u32 fifo_count;

struct fifo_buf{
    u32 count;
    u32 array[256];
}error_chirp;

struct fifo_buf error_buf[128]; //처프 이미지 한장 다 담을만큼 만들기

static void radar_udp_recv(void *arg, struct udp_pcb *tpcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    u8 header[RADAR_HEADER_BYTES];
    u32 next;
    u32 i;
    

    LWIP_UNUSED_ARG(arg);
    LWIP_UNUSED_ARG(tpcb);
    LWIP_UNUSED_ARG(addr);

    if (p == NULL)
    {
        return;
    }

    /*
     * 첫 UDP packet만 진단
     */
    udp_callback_count++;

    if (udp_callback_count == 1U)
    {
        xil_printf("UDP callback: len=%u src_port=%u\r\n", (unsigned)p->tot_len, (unsigned)port);
    }

    /*
     * Mode4 packet = 1032 bytes
     */
    if (p->tot_len != RADAR_PACKET_BYTES)
    {
        pbuf_free(p);
        return;
    }

    /*
     * Header 8 bytes
     */
    if (pbuf_copy_partial(p, header, RADAR_HEADER_BYTES, 0U) != RADAR_HEADER_BYTES)
    {
        pbuf_free(p);
        return;
    }

    /*
     * Mode4 magic
     */
    if ((header[0] != 0x20U) || (header[1] != 0x15U))
    {
        pbuf_free(p);
        return;
    }

    /*
     * chirp = 0 ~ 127
     */
    if (header[2] >= 128U)
    {
        pbuf_free(p);
        return;
    }

    /*
     * Radar internal ping-pong buffer = 0 / 1
     */
    if (header[3] > 1U)
    {
        pbuf_free(p);
        return;
    }

    /*
     Ring queue full check
     처음에는 0으로 돌고 그 다음부터 1.. 2...이렇게 
     */
    next = (radar_wr + 1U) % UDP_QUEUE_SIZE;

    if (next == radar_rd)
    {
        radar_queue_overflow++;

        pbuf_free(p);
        return;
    }

    /*
     * Current queue slot
     */
    dst = &radar_queue[radar_wr]; //32개의 큐의 주소중 잴 먼저온걸 받아와서
    
    
    /*
     * IQ DDR destination
     */
    dst->iq = (u32 *)(UINTPTR)(RADAR_IQ_BASE + radar_wr * RADAR_IQ_BYTES); //한줄씩 저장하기 위한 포인터 이동

    /*
     * chirp index
     */
    dst->chirp = header[2];
    int check_num = check_chirp();

    
    /*
     * frame SEQ, big endian
     */
    dst->seq = ((u32)header[4] << 24) | ((u32)header[5] << 16) | ((u32)header[6] << 8) | (u32)header[7];

    /*
     * IQ payload 1024 bytes -> DDR
     */

    if(!check_num){// 만약 순서가 뒤섞였다면 fifo 버퍼에 처프 넘버와 함께 저장할것
        if (fifo_count < 128U)
    {
        error_buf[fifo_count].count = header[2];

        if (pbuf_copy_partial(p, error_buf[fifo_count].array, 1024U, RADAR_HEADER_BYTES) == 1024U)
        {
            fifo_count++;
        }
    }

    pbuf_free(p);
    return;
    } 

    if (!flag_first_frame)
{
    /*
     * baseline은 반드시 chirp 0부터 시작
     */
    if (line_first == 0U)
    {
        if (header[2] != 0U)
        {
            pbuf_free(p);
            return;
        }

        first_frame_seq = dst->seq;
    }

    /*
     * 동일 SEQ + chirp 0,1,2,...127 확인
     */
    if ((dst->seq != first_frame_seq) || (header[2] != (u8)line_first))
    {
        line_first = 0U;

        pbuf_free(p);
        return;
    }

    u32 base = (u32)line_first * 256U;

    if (pbuf_copy_partial(p, &pointer_first_image->iq[base], 1024U, RADAR_HEADER_BYTES) != 1024U) // 내부 패킷중에 로스가 있다면 
    {
        line_first = 0U;

        pbuf_free(p);
        return;
    }

    for (u32 i = 0U; i < 256U; i++)
    {
        u32 w = pointer_first_image->iq[base + i];
        pointer_first_image->iq[base + i] = (w << 16) | (w >> 16);
    }

    line_first++;

    if (line_first >= 128U) // 256 x 128 개씩 2개 안테나의 초기값을 전부 저장 
    {
        pointer_first_image -> seq = first_frame_seq;
        flag_first_frame = 1U;
    }

    pbuf_free(p);
    return;
}
    

    if (pbuf_copy_partial(p, dst->iq, RADAR_PAYLOAD_BYTES, RADAR_HEADER_BYTES)!= RADAR_PAYLOAD_BYTES)
    {
        pbuf_free(p);
        return;
    }
    
    //for (i = 0U;i < RADAR_IQ_WORDS; i++)
    //{
    //    u32 w = dst->iq[i];

    //    dst->iq[i] = (w << 16) | (w >> 16); // 실수 허수 위치 바꾸기
    //}

    radar_rx_count++; // 일단은 쓸일 없지만 나중에 디버깅용으로 유지
    radar_wr = next;

    pbuf_free(p);
}

FirstRadarFrame *first_radar_pointer(void)
{
    return pointer_first_image;
}

void radar_udp_start(void)
{
    err_t err;


    pcb = udp_new();
    if (pcb == NULL)
    {
        xil_printf("UDP: PCB create failed\r\n");
        return;
    }


    /*
     * Zynq local UDP port = 40001
     */
    err = udp_bind(pcb, IP_ADDR_ANY, ZYNQ_UDP_PORT);


    if (err != ERR_OK)
    {
        xil_printf("UDP: Unable to bind port %d, err=%d\r\n", ZYNQ_UDP_PORT, err);
        udp_remove(pcb);
        pcb = NULL;
        return;
    }


    /*
     * Radar UDP callback 등록
     */
    udp_recv(pcb, radar_udp_recv, NULL);
    xil_printf( "UDP receiver ready on port %d\r\n", ZYNQ_UDP_PORT);
}


int radar_packet_available(void)
{
    return (radar_rd != radar_wr); // 둘이 가리키는게 다르다는건 아직 읽을게 남았다
}

// 얘가 지금 던져야할 처프들 담고있는 버퍼역할임
RadarPacket *radar_packet_get(void)
{
    /*
     * packet 없음
     */
    if (radar_rd == radar_wr)
    {
        return NULL;
    }


    return &radar_queue[radar_rd];
}


void radar_packet_release(void)
{
    /*
     * 현재 packet을 모두 처리한 후 호출
     */
    if (radar_rd != radar_wr) // 읽는 번호와 쓰는 번호가 같지 않다면
    {
        radar_rd = (radar_rd + 1U) % UDP_QUEUE_SIZE; // 읽어야 할 주소를 한칸 뒤로
    }
}


u32 radar_get_overflow_count(void)
{
    return radar_queue_overflow;
}

static int chirp_count = 0;
static int lose_arm_rate_chirp_count = 0;

int check_chirp(){
    //처프 번호가 순서대로가 아니라면 
    if(dst->chirp != chirp_count){
    chirp_count = (dst->chirp + 1) % 128; // 호출마다 실행
    lose_arm_rate_chirp_count++;
    xil_printf( "error %d\r\n", lose_arm_rate_chirp_count);


    return 0;    
    }
    
    //처프 번호가 순서대로라면
    else{
    chirp_count = (chirp_count + 1U) % 128U; // 호출마다 실행
    
    return 1;    
    }
    
}
