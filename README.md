# Real-Time FMCW Radar Signal Processing on Eclypse Z7

The Zynq-7000 programmable logic applies windowing before both the range and Doppler FFTs, then runs a streaming 2-D CA-CFAR detector written in Verilog. The live system sends command `03` to the radar over TCP, receives samples over UDP, and sends detection coordinates to the PC over UART.

Infineon 24 GHz 레이더에서 들어오는 **2채널 데이터를 초당 16프레임씩** 처리하고 PC에서 검출 결과를 확인했습니다. 직접 설계한 2차원 CA-CFAR(Cell Averaging Constant False Alarm Rate) 회로는 라인 버퍼로 이웃 셀을 모으고, 출력이 지연될 때 앞단의 데이터와 제어 신호를 함께 멈춥니다.

[실시간 시스템](#live) · [CA-CFAR 구조](#rtl) · [검증 결과](#results) · [코드와 실행 조건](#setup)

<a id="live"></a>

## 실시간 시스템

레이더에 **TCP로 제어 명령 `03`을 전송**합니다. 레이더가 보내는 측정 데이터는 PS가 UDP로 수신하고, 처리 후 검출 좌표를 UART로 PC에 전송합니다.

실내 실험에서 두 채널의 128 × 128 프레임을 16 FPS로 수신해 관측 구간 동안 프레임 유실 없이 처리했습니다. 복도에서 사람이 약 13~15 m 떨어져 있을 때도 검출을 확인했습니다. 이 거리는 해당 실험에서 관측한 값입니다.

```mermaid
flowchart TD
    CTRL["제어 명령 03"] -->|TCP| RAD["Infineon 24 GHz · 2채널"]
    RAD -->|UDP · 측정 데이터| RX["PS · 패킷 수신 및 메모리 저장"]
    RX -->|DMA0| WR["PL · 거리 방향 윈도잉"]
    WR --> R["PL · Range FFT"]
    R -->|DMA0 결과 저장| MEM["MEM · Range FFT 결과 누적"]
    MEM -->|필요량 누적 후 DMA1로 한 줄씩 전송| WD["PL · 도플러 방향 윈도잉"]
    WD --> D["PL · Doppler FFT"]
    D --> C["PL · 2-D CA-CFAR"]
    C -->|DMA1 · 검출 결과 반환| PS["PS · 검출 좌표 추출"]
    PS -->|UART 좌표 전송| PC["PC · 시각화"]
```

**1단계 · 거리 처리** — PS가 레이더 패킷을 수신하면 DMA0로 입력 데이터를 PL에 보냅니다. PL은 입력 샘플에 윈도우를 적용한 뒤 Range FFT를 수행합니다. DMA0는 그 결과를 메모리에 다시 저장합니다.

**2단계 · 도플러 처리와 검출** — Range FFT 결과가 메모리에 충분히 쌓이면 DMA1이 한 줄씩 읽어 PL로 전송합니다. PL은 각 줄에 도플러 방향 윈도우를 적용한 뒤 Doppler FFT와 CA-CFAR를 차례로 수행합니다. PS는 DMA1을 통해 검출 결과를 받아 좌표를 추출하고 UART로 PC에 전송합니다.

실시간 시연의 UART 결과는 printf 로 함수로 처리 했습니다. 받아서 matlab에서 해석하고 누적 결과를 표시합니다. 

<a id="rtl"></a>

## CA-CFAR 구조

[최상위 RTL](./cfar_full_chain_global_ce_top/cfar_full_chain_global_ce_top)은 FFT 결과를 AXI4-Stream으로 받아 각 셀의 전력을 계산합니다. 주변 잡음보다 충분히 강한 셀은 전력값을 출력하고 나머지 셀은 0으로 채웁니다.

```mermaid
flowchart TD
    IQ["FFT 입력 · 32-bit I/Q"] --> P["전력 계산 · I² + Q²"]
    P --> K["행 경계 확장 및 7행 라인 버퍼"]
    K --> S["열별 전력 합 · 보호 영역 합 · 중심 셀"]
    S --> W["13열 슬라이딩 윈도우"]
    W --> DEC{"중심 셀 전력이 임계값을 초과하는가?"}
    DEC -->|예| HIT["중심 셀 전력 하위 32비트"]
    DEC -->|아니요| ZERO["0"]
    HIT --> BUF["핑퐁 버퍼"]
    ZERO --> BUF
    BUF --> OUT["AXI DMA · S2MM"]
```

- **검출 기준** — 7행 × 13열의 91개 셀 중 중심 셀과 보호 영역 3행 × 5열을 제외한 76개 셀로 잡음을 추정합니다. 하드웨어는 나눗셈을 피하기 위해 `중심 셀 전력 × 76 > 훈련 셀 전력 합 × ALPHA_NUM`을 비교합니다.
- **경계 처리** — 프레임 시작 부분의 6개 행과 각 행의 첫 12개 열을 다시 사용해 가장자리에서도 같은 크기의 윈도우를 구성합니다.
- **정지 시 데이터 보존** — ILA에서 일부 단계의 valid 신호가 한 클럭 먼저 내려가며 데이터가 유실되는 현상을 확인했습니다. 공통 `pipeline_ce`로 앞단의 버퍼 접근, 포인터와 valid 갱신을 함께 제어하도록 변경했습니다.

<a id="results"></a>

## 검증 결과

### 128 × 256 데이터 200프레임 처리 시간

아래 시간은 200프레임 전체의 측정값입니다. PC는 9세대 Intel Core i5 2.9 GHz, 보드는 Eclypse Z7을 사용했습니다. CFAR 단독 하드웨어 측정에는 DMA 전송이 포함됩니다.

| 처리 구간 | MATLAB | Zynq | MATLAB 시간 ÷ Zynq 시간 |
| --- | ---: | ---: | ---: |
| CA-CFAR 단독 | 84.577 ms | 56.260 ms | **1.50배** |
| FFT 및 CA-CFAR 전체 | 205.152 ms | 202.034 ms | **1.02배** |

CFAR 단독 실행 시간은 28.317 ms 줄었고 전체 경로에서는 3.118 ms 줄었습니다. 각 구간의 기여도는 개별 계측이 필요합니다.

### 오경보 확률

복소 백색 가우시안 잡음을 입력하고 경계 영역을 제외한 유효 셀에서 오검출 비율을 측정했습니다. 목표 오경보 확률은 10⁻⁶입니다.

| 실험 | MATLAB | 하드웨어 |
| --- | ---: | ---: |
| CA-CFAR 단독 | 1.3437 × 10⁻⁶ | 1.0078 × 10⁻⁶ |
| 전체 경로 | 1.343 × 10⁻⁶ | 1.0043 × 10⁻⁶ |

위 수치는 개발 당시 기록한 결과입니다. 희소한 오경보를 200프레임에서 추정했으므로 표의 작은 차이만으로 두 구현의 우열을 판단하기 어렵습니다.

**재현 전에 임계 계수를 확인하세요.** 공개된 [최상위 RTL](./cfar_full_chain_global_ce_top/cfar_full_chain_global_ce_top)의 기본값은 `ALPHA_NUM = 10`이고 [MATLAB](./matlab/project2_pfa_test)은 `CFAR_ALPHA = 15`입니다. 최상위 모듈은 이 값을 하위 판정부에 전달합니다. MATLAB을 기준으로 비교할 경우 Vivado의 실제 인스턴스에서도 15를 지정하고 합성 결과에 반영됐는지 확인하세요. 훈련 셀 76개와 독립 잡음을 가정하면 계수 15에서 이론값은 약 1.13 × 10⁻⁶입니다.

### CA-CFAR IP 구현 결과

| 클럭 | Slice LUT | FF | BRAM | DSP | Setup 여유 | Hold 여유 |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 MHz | 8,182 | 19,456 | 3.5 | 2 | +0.015 ns | +0.023 ns |

<a id="setup"></a>

## 코드와 실행 조건

| 위치 | 역할 |
| --- | --- |
| [cfar_full_chain_global_ce_top/](./cfar_full_chain_global_ce_top/) | 전력 계산, 라인 버퍼, 합산, 임계값 판정, DMA 출력에 사용하는 Verilog 모듈 6개 |
| [vitis_main](./vitis_main) · [tcp_perf_client.c](./tcp_perf_client.c) | 전체 경로의 TCP 수신, DMA0 및 DMA1 제어, PS 전치, 결과 반환 |
| [vitis_cfar_solo_test/](./vitis_cfar_solo_test/) | DMA0와 CFAR를 직접 연결하는 단독 시험용 Vitis 코드 |
| [matlab/project2_pfa_test](./matlab/project2_pfa_test) | 잡음 생성, TCP 송수신, 소프트웨어 기준 연산, 오경보 집계 |

### 공개된 MATLAB·Vitis 검증 코드

검증 코드에서는 MATLAB이 Zynq 보드에 TCP로 연결해 데이터를 주고받습니다. 이 연결의 상대는 보드입니다. 실시간 시연에서 명령 `03`을 받는 장치는 레이더입니다.

1. **전체 경로**에서는 DMA0로 Range FFT를 수행한 뒤 PS가 DDR의 데이터를 전치합니다. DMA1으로 Doppler FFT와 CA-CFAR를 거쳐 결과를 PC로 반환합니다.
2. **단독 경로**에서는 DMA0를 CA-CFAR에 바로 연결합니다. MATLAB 기준 연산도 동일한 입력과 처리 단계를 사용해야 단독 비교가 가능합니다. 현재 MATLAB 스크립트의 소프트웨어 처리에는 두 FFT가 포함되므로, 단독 시험에서는 양쪽에 같은 FFT 결과를 입력하도록 맞춥니다.

### MATLAB·Vitis 검증 환경 준비

1. Vivado에서 사용할 경로에 맞게 Zynq PS, AXI DMA 및 처리 IP를 연결합니다. 공개 저장소에는 전체 Vivado 프로젝트, 보드용 XSA와 비트스트림이 포함되어 있지 않습니다.
2. 확장자가 없는 RTL 파일은 `.v`, Vitis의 C 소스는 `.c`, MATLAB 스크립트는 `.m`으로 복사해 사용합니다. 선택한 경로의 Vitis 소스만 빌드하고 BSP의 lwIP, 타이머, DMA 주소 및 DDR 버퍼 범위를 확인합니다.
3. PC와 보드를 분리된 실험망에 연결합니다. MATLAB의 접속 대상 주소에 보드의 IP를 지정하고 검증용 TCP 포트 `5001`을 확인합니다. 보드 프로그램을 먼저 실행합니다.
4. MATLAB에서 `wgn`을 제공하는 Communications Toolbox를 준비합니다. 기본 시험은 수신 채널 1개, 128 × 256 셀, 200프레임입니다. 프레임마다 4바이트 인덱스와 32비트 복소 샘플 32,768개를 전송합니다.
5. 처리 결과를 받을 때 프레임 수와 배열 방향을 확인한 뒤, 같은 임계 계수와 유효 영역에서 소프트웨어와 하드웨어의 오검출 수를 비교합니다.

<details>
<summary>Vitis 2025.x 및 lwIP 환경 메모</summary>

기존 개발 환경은 Eclypse Z7의 Vitis TCP 예제와 lwIP 2.2.0을 사용했습니다. `MacConfig_SgmiiPcs` 링크 오류가 발생하면 BSP의 PHY 설정과 `xemacpsif_physpeed.c`를 확인하세요. 개발 당시 사용한 빈 함수는 특정 환경의 임시 조치로, 실제 PHY 설정이 필요한 환경에서는 정상적인 초기화를 건너뛸 수 있습니다.

</details>


</details>

