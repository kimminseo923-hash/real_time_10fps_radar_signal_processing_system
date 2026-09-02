clear;
clc;

%% =========================================================
% UART 설정
% =========================================================
port = "COM3";
baud = 115200;

s = serialport(port, baud);
configureTerminator(s, "CR/LF");
flush(s);

disp("UART connected");


%% =========================================================
% 128 x 128 Target Map
% =========================================================
RANGE_BINS = 128;
DOPPLER_MIN = -64;
DOPPLER_MAX = 63;

targetMap = zeros(128, 128);


%% =========================================================
% Figure 생성
% =========================================================
fig = figure;

hImg = imagesc( ...
    0:127, ...
    -64:63, ...
    targetMap);

axis xy;

xlabel("Range Bin");
ylabel("Doppler Bin");

title("Radar Target Map");

xlim([0 127]);
ylim([-64 63]);

colorbar;
caxis([0 1]);

grid on;


%% =========================================================
% Enter 키 Clear 설정
% =========================================================
setappdata(fig, "clearRequested", false);

fig.WindowKeyPressFcn = @keyPressCallback;


%% =========================================================
% FPS counter
% =========================================================
totalFrames = 0;
fpsFrames = 0;
fpsTimer = tic;

currentFps = 0;


%% =========================================================
% Main Loop
% =========================================================
while ishandle(hImg)

    %% -----------------------------------------------------
    % Figure 키 입력 처리
    % -----------------------------------------------------
    drawnow limitrate;

    if getappdata(fig, "clearRequested")

        targetMap(:) = 0;

        hImg.CData = targetMap;

        setappdata(fig, "clearRequested", false);

        disp("Target map cleared");

        drawnow;
    end


    %% -----------------------------------------------------
    % UART 한 줄 수신
    % -----------------------------------------------------
    try
        line = readline(s);
    catch
        continue;
    end

    line = strtrim(line);


    %% -----------------------------------------------------
    % Target 데이터 없는 줄은 무시
    % -----------------------------------------------------
    if ~contains(line, "(")
        continue;
    end


    %% -----------------------------------------------------
    % 예:
    % "(117,-7)(5,7)(117,-12)"
    %
    % Range Bin, Doppler Bin 추출
    % -----------------------------------------------------
    tokens = regexp( ...
        line, ...
        '\((\d+),(-?\d+)\)', ...
        'tokens');


    if isempty(tokens)
        continue;
    end


    %% =====================================================
    % 유효한 UART 한 줄 = Radar 1 frame
    % =====================================================
    totalFrames = totalFrames + 1;
    fpsFrames = fpsFrames + 1;


    %% =====================================================
    % Target 누적
    %
    % 이전 frame의 점을 지우지 않음
    % =====================================================
    for k = 1:length(tokens)

        rangeBin = str2double(tokens{k}{1});
        dopplerBin = str2double(tokens{k}{2});


        %% Range 범위 검사
        if rangeBin < 0 || rangeBin > 127
            continue;
        end


        %% Doppler 범위 검사
        if dopplerBin < -64 || dopplerBin > 63
            continue;
        end


        %% MATLAB index 변환
        %
        % Range:
        % 0 ~ 127
        % ↓
        % 1 ~ 128
        %
        % Doppler:
        % -64 ~ 63
        % ↓
        % 1 ~ 128
        % -------------------------------------------------
        rangeIndex = rangeBin + 1;
        dopplerIndex = dopplerBin + 65;


        %% Target 누적
        targetMap(dopplerIndex, rangeIndex) = 1;

    end


    %% =====================================================
    % 실제 수신 FPS 계산
    % =====================================================
    elapsed = toc(fpsTimer);

    if elapsed >= 1.0

        currentFps = fpsFrames / elapsed;

        fprintf( ...
            "FPS = %.2f, Total frames = %d\n", ...
            currentFps, ...
            totalFrames);

        fpsFrames = 0;
        fpsTimer = tic;

    end


    %% =====================================================
    % 화면 갱신
    % =====================================================
    hImg.CData = targetMap;

    title(sprintf( ...
        "Radar Target Map | Frame=%d | FPS=%.1f | Enter=Clear", ...
        totalFrames, ...
        currentFps));


    drawnow limitrate;

end


%% =========================================================
% Key Callback
% =========================================================
function keyPressCallback(fig, event)

    if strcmp(event.Key, "return") || ...
       strcmp(event.Key, "enter")

        setappdata(fig, "clearRequested", true);

    end

end
