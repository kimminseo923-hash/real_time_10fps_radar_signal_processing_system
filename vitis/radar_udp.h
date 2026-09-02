#ifndef RADAR_UDP_H
#define RADAR_UDP_H

#include "xil_types.h"

#define RADAR_IP_ADDRESS       "192.168.0.30"

#define RADAR_TCP_PORT         23U
#define RADAR_UDP_PORT         40050U
#define ZYNQ_UDP_PORT          40001U

#define RADAR_PACKET_BYTES     1032U
#define RADAR_HEADER_BYTES     8U
#define RADAR_PAYLOAD_BYTES    1024U
#define RADAR_IQ_WORDS         256U

#define UDP_QUEUE_SIZE         256U

typedef struct
{
    u32 seq;
    u8 chirp;
    u8 reserved[3];

    u32 *iq;

} RadarPacket;

typedef struct
{
    u32 seq;
    u8 chirp;
    u8 reserved[3];

    u32 iq[256U * 128U]; // 128칸짜리 32비트 배열이 한칸일거 같음  

} FirstRadarFrame;

void radar_udp_start(void);
void print_app_header(void);

int radar_packet_available(void);
RadarPacket *radar_packet_get(void);
void radar_packet_release(void);
u32 radar_get_overflow_count(void);

#endif
