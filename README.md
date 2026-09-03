# real_time_10fps_radar_signal_processing_system
프로젝트2 를 기반으로 윈도잉,전치 ip를 추가하여 pl 영역에서 레이더 처리 파이프라인을 구현
rtl로 짠 7x7커널로 수정(128 x 128 이미지로 변경)
radar - udp - 패킷 수신(체크) - 최초 이미지 1장은 배경 차분용으로 저장 - dma 구동 - pl - hamming windowing - fft ip - 전치 - hamming windowing - fft ip - cfar ca - dma - 출력

vivado에서 비트스트림을 생성한걸 기반으로 플렛폼을 만든 경우 다음을 진행해야함 C:/Users/kimmi/vitis_work/(Recent Workspaces)/(플렛폼 이름)/ps7_cortexa9_0/standalone_ps7_cortexa9_0/bsp/libsrc/lwip220/src/lwip-2.2.0/contrib/ports/xilinx/netif/xemacpsif_physpeed.c
를 로컬디스크c or 위치에따라 다른 곳에서 검색후 맨 아래에 
// Vitis 2025.x lwip220 Linker Error Fix (Dummy Function) 
void MacConfig_SgmiiPcs(XEmacPs *xemacpsp, u32_t phy_addr) { (void)xemacpsp; (void)phy_addr; } 를 추가해줄것

이후 그 플렛폼 위에서 app을 만들고 radar_udp,tcp 넷을 추가해야한다 
미리 pc에서 4개의 파일을(txt 형식 안됨) 만들고 src(우클릭) -> import 방식으로 추가해주기
cmake가서 기존의 udp의 collect 문 지우고 
collect (PROJECT_LIB_SOURCES radar_udp.c)
collect (PROJECT_LIB_SOURCES radar_tcp.c) 를 추가해주기
이후 있던 udp_pref_server 예제의 c 파일과 h(헤더) 지우고 main 수정해주면 된다.

vitis는 tcp_client 예제 이용하고 main문과 tcp_pref 말고는 수정사항이 없었다 zynq에서 타이머 키는것 진행해야하고 예제에서 필요로하는 설정 조건 맞추는것은 따로 진행해야한다.

---- 추후 수정사항 ----

출력 수단인 UART의 BW가 너무 느리다. 
고속 UART 도입하거나 cpu하나를 더 깨워서 패킷 수신 전담으로 굴리는것을 고려
cfar 단독 가우시안 노이즈 테스트는 정상동작 확인했는데 fft ip 붙힌 뒤로 이상하게 노이즈가 올라오는건 아직 못 잡았다.
지금 전치를 cpu가 아닌 pl 영역의 ip가 담당하는 상태 + 윈도잉까지 추가되었으니 이를 추후에 검증해야할것으로 보이며
윈도잉의 경우는 단순 가우시안 노이즈로 검증이 가능할지 수식적인 고려부터 들어가야 할것같다.

pl 로직 자체는 구조적으로 인한 도플러,레인지 축 방향으로 3칸 딜레이 말고는 큰 이상이 없었음, 다만 fft 이후 파워가 side 로브 등으로 퍼지는건 확인함
패킷 수신은 검사용 함수 check_chirp()를 이용하였을때 아직 패킷 로스가 없는걸 확인 가능했다. - 다만 자체 제작 함수라서 정말 패킷 로스가 없는건지 엄밀한 검증은 아니다.

---- 구현 ----

UDP server 예제 생성
- vivado에서 dma - 레인지 윈도잉 포트 - fft - 전치 - 도플러 윈도잉 포트 - fft 순으로 axi 통신규격을 고려해서 연결해야한다.
- main문 변경
- udp_perf 관련 c와 해더를 제거
- radar_udp.c와 해더 radar_tcp.c와 해더 생성, tcp는 레이더에 명령을 보내는 용도 , udp는 패킷을 지속적으로 수신받는 용도
- "hamming_128.mem" 를 비바도 프로젝트에 넣어줘야한다.



------9/3 수정 --------

차분이 잘못된 위상 정보를 집어넣어서 실수성분(대칭적인 위상) 을 만들고 있을지도 모른다 생각하여 완전히 제거
검출 임계값을 크게 높혔다.
초기에 실수 허수 위치를 변경하였는데 이로인한 음수값 오류가 있어서 이 과정도 제외
지금의 데이터는 그냥 패킷 - dma로 바로 직행하는 구조
uart에서 20개의 데이터 빈을 프레임당 보내도록 해도 아직 패킷은 버퍼를 초과하지는 않는것으로 보인다
pl 영역 전치와 윈도잉 과정에서 데이터가 섞일일을 없을것으로 보이나 휴먼 에러가 있을수도 있다. 

여전히 실수처럼 보이는데 이게 이유가 뭔지 다시 검증해볼것
일단 동작 가능하며, 대상 추적할 정도의 양은 나온다

