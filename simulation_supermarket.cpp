#include "framework.h"
#include "Resource.h"
#include "simulation_supermarket.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <codecvt>
#include <ctime>
#include <iomanip>
#include <random>
#include <sstream>
#include "sqlite3.h"
#include <string>
#include <thread>
#include <vector>

#define MAX_LOADSTRING 100
#define WM_UPDATE_UI (WM_USER + 1)

std::atomic<bool> simulationRunning{ false };
std::atomic<bool> finished{ false };
std::thread simulationThread;

HWND g_hMainWnd = nullptr;
HINSTANCE hInst = nullptr;
WCHAR szTitle[MAX_LOADSTRING];
WCHAR szWindowClass[MAX_LOADSTRING];

std::vector<std::vector<int>> queues;
std::vector<double> cashierBusyTime;
std::vector<int> queueHistory;

double kas[20] = { 0.0 };
double currentTime = 0.0;
double simulationHours = 8.0;
double arrivalRate = 30.0;
double serviceTime = 5.0 / 60.0;

int totalArrived = 0;
int totalCompleted = 0;
int maxQueue = 0;
int numKass = 4;
bool running = true;

HWND hLambda = nullptr;
HWND hKassCount = nullptr;
HWND hSimTime = nullptr;
HWND hStartButton = nullptr;
HWND hRestartButton = nullptr;
HWND hSaveButton = nullptr;
HWND hViewResultsButton = nullptr;
HWND hLambdaLabel = nullptr;
HWND hKassCountLabel = nullptr;
HWND hSimTimeLabel = nullptr;
HWND hControlsGroup = nullptr;

HBITMAP hHumanBitmap = nullptr;
HBITMAP hKasirBitmap = nullptr;
HBITMAP hKasaBitmap = nullptr;

ATOM MyRegisterClass(HINSTANCE hInstance);
BOOL InitInstance(HINSTANCE, int);
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
void DrawQueueAndKass(HDC hdc);
void DrawTextInfo(HDC hdc);
void DrawIdleHint(HDC hdc);
void DrawRunningInfo(HDC hdc);
void DrawStatisticsGraph(HDC hdc, const RECT& rect);
void ResetSimulation();
bool UpdateParamsFromInputs(HWND hWnd);
bool SaveResultsToDatabase(int processed, int inQueue, int maxQueueValue, double lambda, int kassCount, double simTime);
void PopulateResultsList(HWND hList);
bool DeleteResultFromDatabase(int id);
void ShowResultsDialog(HWND hWnd);
bool LoadBitmapsFromResources(HWND hWnd);
void LayoutMainControls(HWND hWnd);

int GetTotalInQueue();
int GetCustomersInService();
int FindIdleCashier();
int FindShortestQueue();
double GetAverageQueueLength();
double GetBusyRatio();
std::wstring FormatDouble(double value, int precision);

int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPWSTR lpCmdLine, _In_ int nCmdShow) {
    srand(static_cast<unsigned int>(time(nullptr)));
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    LoadStringW(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
    LoadStringW(hInstance, IDC_SIMULATIONSUPERMARKET, szWindowClass, MAX_LOADSTRING);
    MyRegisterClass(hInstance);

    if (!InitInstance(hInstance, nCmdShow)) {
        return FALSE;
    }

    MSG msg = {};
    while (GetMessage(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return static_cast<int>(msg.wParam);
}

ATOM MyRegisterClass(HINSTANCE hInstance) {
    WNDCLASSEXW wcex = {};
    wcex.cbSize = sizeof(WNDCLASSEX);
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WndProc;
    wcex.hInstance = hInstance;
    wcex.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_SIMULATIONSUPERMARKET));
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wcex.lpszClassName = szWindowClass;
    wcex.hIconSm = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_SMALL));
    return RegisterClassExW(&wcex);
}

BOOL InitInstance(HINSTANCE hInstance, int nCmdShow) {
    hInst = hInstance;
    HWND hWnd = CreateWindowW(
        szWindowClass,
        szTitle,
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,
        0,
        1360,
        820,
        nullptr,
        nullptr,
        hInstance,
        nullptr
    );

    g_hMainWnd = hWnd;
    if (!hWnd) {
        return FALSE;
    }

    if (!LoadBitmapsFromResources(hWnd)) {
        return FALSE;
    }

    hControlsGroup = CreateWindowW(L"BUTTON", L"Параметры моделирования", WS_VISIBLE | WS_CHILD | BS_GROUPBOX, 12, 8, 340, 300, hWnd, nullptr, hInst, nullptr);

    hLambdaLabel = CreateWindowW(L"STATIC", L"Лямбда (заявок/час):", WS_VISIBLE | WS_CHILD, 24, 36, 176, 24, hWnd, nullptr, hInst, nullptr);
    hLambda = CreateWindowW(L"EDIT", L"30", WS_VISIBLE | WS_CHILD | WS_BORDER | ES_AUTOHSCROLL, 206, 34, 110, 28, hWnd, nullptr, hInst, nullptr);

    hKassCountLabel = CreateWindowW(L"STATIC", L"Количество касс:", WS_VISIBLE | WS_CHILD, 24, 72, 176, 24, hWnd, nullptr, hInst, nullptr);
    hKassCount = CreateWindowW(L"EDIT", L"4", WS_VISIBLE | WS_CHILD | WS_BORDER | ES_AUTOHSCROLL, 206, 70, 110, 28, hWnd, nullptr, hInst, nullptr);

    hSimTimeLabel = CreateWindowW(L"STATIC", L"Время моделирования (ч):", WS_VISIBLE | WS_CHILD, 24, 108, 176, 24, hWnd, nullptr, hInst, nullptr);
    hSimTime = CreateWindowW(L"EDIT", L"8", WS_VISIBLE | WS_CHILD | WS_BORDER | ES_AUTOHSCROLL, 206, 106, 110, 28, hWnd, nullptr, hInst, nullptr);

    hStartButton = CreateWindowW(L"BUTTON", L"Запустить моделирование", WS_VISIBLE | WS_CHILD, 24, 156, 292, 34, hWnd, reinterpret_cast<HMENU>(1), hInst, nullptr);
    hRestartButton = CreateWindowW(L"BUTTON", L"Сбросить и ввести заново", WS_VISIBLE | WS_CHILD | WS_DISABLED, 24, 198, 292, 34, hWnd, reinterpret_cast<HMENU>(2), hInst, nullptr);
    hSaveButton = CreateWindowW(L"BUTTON", L"Сохранить результат", WS_VISIBLE | WS_CHILD | WS_DISABLED, 24, 240, 292, 34, hWnd, reinterpret_cast<HMENU>(3), hInst, nullptr);
    hViewResultsButton = CreateWindowW(L"BUTTON", L"Открыть сохранённые результаты", WS_VISIBLE | WS_CHILD, 24, 282, 292, 34, hWnd, reinterpret_cast<HMENU>(4), hInst, nullptr);

    LayoutMainControls(hWnd);

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);
    return TRUE;
}

void LayoutMainControls(HWND hWnd) {
    RECT clientRect{};
    GetClientRect(hWnd, &clientRect);

    const int groupLeft = 12;
    const int groupTop = 10;
    const int groupWidth = 360;
    const int groupHeight = 328;
    const int innerLeft = groupLeft + 12;
    const int labelWidth = 180;
    const int editLeft = groupLeft + 192;
    const int editWidth = 112;
    const int buttonWidth = groupWidth - 24;

    if (hControlsGroup) {
        MoveWindow(hControlsGroup, groupLeft, groupTop, groupWidth, groupHeight, TRUE);
    }

    if (hLambdaLabel) MoveWindow(hLambdaLabel, innerLeft, groupTop + 26, labelWidth, 24, TRUE);
    if (hLambda) MoveWindow(hLambda, editLeft, groupTop + 24, editWidth, 28, TRUE);

    if (hKassCountLabel) MoveWindow(hKassCountLabel, innerLeft, groupTop + 62, labelWidth, 24, TRUE);
    if (hKassCount) MoveWindow(hKassCount, editLeft, groupTop + 60, editWidth, 28, TRUE);

    if (hSimTimeLabel) MoveWindow(hSimTimeLabel, innerLeft, groupTop + 98, labelWidth, 24, TRUE);
    if (hSimTime) MoveWindow(hSimTime, editLeft, groupTop + 96, editWidth, 28, TRUE);

    if (hStartButton) MoveWindow(hStartButton, innerLeft, groupTop + 146, buttonWidth, 34, TRUE);
    if (hRestartButton) MoveWindow(hRestartButton, innerLeft, groupTop + 188, buttonWidth, 34, TRUE);
    if (hSaveButton) MoveWindow(hSaveButton, innerLeft, groupTop + 230, buttonWidth, 34, TRUE);
    if (hViewResultsButton) MoveWindow(hViewResultsButton, innerLeft, groupTop + 272, buttonWidth, 34, TRUE);
}

bool LoadBitmapsFromResources(HWND hWnd) {
    hHumanBitmap = static_cast<HBITMAP>(LoadImage(hInst, MAKEINTRESOURCE(IDB_HUMAN), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
    hKasirBitmap = static_cast<HBITMAP>(LoadImage(hInst, MAKEINTRESOURCE(IDB_KASIR), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
    hKasaBitmap = static_cast<HBITMAP>(LoadImage(hInst, MAKEINTRESOURCE(IDB_KASA), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));

    if (!hHumanBitmap || !hKasirBitmap || !hKasaBitmap) {
        MessageBox(hWnd, L"Не удалось загрузить встроенные графические ресурсы приложения.", L"Ошибка", MB_ICONERROR);
        return false;
    }

    return true;
}


bool SaveResultsToDatabase(int processed, int inQueue, int maxQueueValue, double lambda, int kassCount, double simTime) {
    sqlite3* db = nullptr;
    char* errMsg = nullptr;

    if (sqlite3_open("simulation_results.db", &db) != SQLITE_OK) {
        MessageBox(nullptr, L"Не удалось открыть базу данных.", L"Ошибка", MB_ICONERROR);
        return false;
    }

    const char* createTableSQL =
        "CREATE TABLE IF NOT EXISTS Results ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "timestamp DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "processed INTEGER,"
        "in_queue INTEGER,"
        "max_queue INTEGER,"
        "lambda REAL,"
        "kass_count INTEGER,"
        "sim_time REAL);";

    if (sqlite3_exec(db, createTableSQL, nullptr, nullptr, &errMsg) != SQLITE_OK) {
        MessageBox(nullptr, L"Не удалось создать таблицу результатов.", L"Ошибка", MB_ICONERROR);
        sqlite3_free(errMsg);
        sqlite3_close(db);
        return false;
    }

    std::stringstream insertSQL;
    insertSQL << "INSERT INTO Results (processed, in_queue, max_queue, lambda, kass_count, sim_time) VALUES ("
              << processed << ", "
              << inQueue << ", "
              << maxQueueValue << ", "
              << lambda << ", "
              << kassCount << ", "
              << simTime << ");";

    if (sqlite3_exec(db, insertSQL.str().c_str(), nullptr, nullptr, &errMsg) != SQLITE_OK) {
        MessageBox(nullptr, L"Не удалось сохранить результат моделирования.", L"Ошибка", MB_ICONERROR);
        sqlite3_free(errMsg);
        sqlite3_close(db);
        return false;
    }

    sqlite3_close(db);
    return true;
}

void PopulateResultsList(HWND hList) {
    sqlite3* db = nullptr;
    sqlite3_stmt* stmt = nullptr;

    if (sqlite3_open("simulation_results.db", &db) != SQLITE_OK) {
        MessageBox(nullptr, L"Не удалось открыть базу данных.", L"Ошибка", MB_ICONERROR);
        return;
    }

    const char* sql = "SELECT id, timestamp, processed, in_queue, max_queue, lambda, kass_count, sim_time FROM Results ORDER BY timestamp DESC;";
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        MessageBox(nullptr, L"Не удалось выполнить запрос к базе данных.", L"Ошибка", MB_ICONERROR);
        sqlite3_close(db);
        return;
    }

    SendMessage(hList, LB_RESETCONTENT, 0, 0);

    std::wstring_convert<std::codecvt_utf8_utf16<wchar_t>> converter;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const int id = sqlite3_column_int(stmt, 0);
        const char* timestampStr = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        const int processed = sqlite3_column_int(stmt, 2);
        const int inQueue = sqlite3_column_int(stmt, 3);
        const int maxQueueValue = sqlite3_column_int(stmt, 4);
        const double lambda = sqlite3_column_double(stmt, 5);
        const int kassCount = sqlite3_column_int(stmt, 6);
        const double simTime = sqlite3_column_double(stmt, 7);

        std::wstring timestamp = timestampStr ? converter.from_bytes(timestampStr) : L"";

        std::wstringstream ss;
        ss << L"ID: " << id
           << L" | " << timestamp
           << L" | Обработано: " << processed
           << L" | В очереди: " << inQueue
           << L" | Макс. очередь: " << maxQueueValue
           << L" | λ: " << FormatDouble(lambda, 2)
           << L" | Касс: " << kassCount
           << L" | Время: " << FormatDouble(simTime, 2) << L" ч";

        const std::wstring item = ss.str();
        const LRESULT index = SendMessage(hList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
        SendMessage(hList, LB_SETITEMDATA, static_cast<WPARAM>(index), id);
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);
}

bool DeleteResultFromDatabase(int id) {
    sqlite3* db = nullptr;
    char* errMsg = nullptr;

    if (sqlite3_open("simulation_results.db", &db) != SQLITE_OK) {
        MessageBox(nullptr, L"Не удалось открыть базу данных.", L"Ошибка", MB_ICONERROR);
        return false;
    }

    std::stringstream deleteSQL;
    deleteSQL << "DELETE FROM Results WHERE id = " << id << ";";

    if (sqlite3_exec(db, deleteSQL.str().c_str(), nullptr, nullptr, &errMsg) != SQLITE_OK) {
        MessageBox(nullptr, L"Не удалось удалить запись.", L"Ошибка", MB_ICONERROR);
        sqlite3_free(errMsg);
        sqlite3_close(db);
        return false;
    }

    sqlite3_close(db);
    return true;
}

INT_PTR CALLBACK ResultsDialogProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM) {
    static HWND hList = nullptr;

    switch (msg) {
    case WM_INITDIALOG:
        hList = GetDlgItem(hDlg, IDC_RESULTS_LIST);
        PopulateResultsList(hList);
        return TRUE;

    case WM_COMMAND:
        if (LOWORD(wParam) == IDC_DELETE_BUTTON) {
            const int index = static_cast<int>(SendMessage(hList, LB_GETCURSEL, 0, 0));
            if (index == LB_ERR) {
                MessageBox(hDlg, L"Сначала выберите запись.", L"Ошибка", MB_ICONERROR);
                return TRUE;
            }

            const int id = static_cast<int>(SendMessage(hList, LB_GETITEMDATA, index, 0));
            if (MessageBox(hDlg, L"Удалить выбранную запись?", L"Подтверждение", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                if (DeleteResultFromDatabase(id)) {
                    PopulateResultsList(hList);
                    MessageBox(hDlg, L"Запись удалена.", L"Готово", MB_ICONINFORMATION);
                }
            }
            return TRUE;
        }

        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
            EndDialog(hDlg, LOWORD(wParam));
            return TRUE;
        }
        break;
    }

    return FALSE;
}

void ShowResultsDialog(HWND hWnd) {
    DialogBox(hInst, MAKEINTRESOURCE(IDD_RESULTS_DIALOG), hWnd, ResultsDialogProc);
}

void SimulationWorker(HWND hWnd) {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::exponential_distribution<> arrivalDistribution(arrivalRate);

    while (!finished.load() && simulationRunning.load()) {
        const double dt = arrivalDistribution(gen);
        currentTime += dt;

        for (int i = 0; i < numKass; ++i) {
            while (kas[i] > 0.0 && kas[i] <= currentTime) {
                ++totalCompleted;

                if (!queues[i].empty()) {
                    queues[i].erase(queues[i].begin());
                    kas[i] += serviceTime;
                    cashierBusyTime[i] += serviceTime;
                } else {
                    kas[i] = 0.0;
                }
            }
        }

        if (currentTime >= simulationHours) {
            finished.store(true);
            break;
        }

        ++totalArrived;
        const int idleCashier = FindIdleCashier();

        if (idleCashier >= 0) {
            kas[idleCashier] = currentTime + serviceTime;
            cashierBusyTime[idleCashier] += serviceTime;
        } else {
            const int queueIndex = FindShortestQueue();
            queues[queueIndex].push_back(totalArrived);
            maxQueue = std::max<int>(maxQueue, static_cast<int>(queues[queueIndex].size()));
        }

        queueHistory.push_back(GetTotalInQueue());

        PostMessage(hWnd, WM_UPDATE_UI, 0, 0);
        Sleep(20);
    }

    simulationRunning.store(false);
    EnableWindow(hStartButton, FALSE);
    EnableWindow(hLambda, FALSE);
    EnableWindow(hKassCount, FALSE);
    EnableWindow(hSimTime, FALSE);
    EnableWindow(hRestartButton, TRUE);
    EnableWindow(hSaveButton, TRUE);
    EnableWindow(hViewResultsButton, TRUE);
    PostMessage(hWnd, WM_UPDATE_UI, 0, 0);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);

        RECT rect;
        GetClientRect(hWnd, &rect);
        FillRect(hdc, &rect, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));

        if (!simulationRunning.load() && !finished.load()) {
            DrawIdleHint(hdc);
        }

        if (simulationRunning.load() && !finished.load()) {
            DrawQueueAndKass(hdc);
            DrawRunningInfo(hdc);
        }

        if (finished.load()) {
            DrawTextInfo(hdc);
            DrawStatisticsGraph(hdc, rect);
        }

        EndPaint(hWnd, &ps);
    }
        return 0;

    case WM_UPDATE_UI:
        InvalidateRect(hWnd, nullptr, TRUE);
        return 0;

    case WM_SIZE:
        LayoutMainControls(hWnd);
        InvalidateRect(hWnd, nullptr, TRUE);
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case 1:
            if (!UpdateParamsFromInputs(hWnd)) {
                return 0;
            }

            finished.store(false);
            ResetSimulation();

            EnableWindow(hStartButton, FALSE);
            EnableWindow(hLambda, FALSE);
            EnableWindow(hKassCount, FALSE);
            EnableWindow(hSimTime, FALSE);
            EnableWindow(hRestartButton, FALSE);
            EnableWindow(hSaveButton, FALSE);
            EnableWindow(hViewResultsButton, FALSE);

            simulationRunning.store(true);
            if (simulationThread.joinable()) {
                simulationThread.join();
            }
            simulationThread = std::thread(SimulationWorker, hWnd);
            return 0;

        case 2:
            finished.store(true);
            simulationRunning.store(false);

            if (simulationThread.joinable()) {
                simulationThread.join();
            }

            EnableWindow(hStartButton, TRUE);
            EnableWindow(hLambda, TRUE);
            EnableWindow(hKassCount, TRUE);
            EnableWindow(hSimTime, TRUE);
            EnableWindow(hRestartButton, FALSE);
            EnableWindow(hSaveButton, FALSE);
            EnableWindow(hViewResultsButton, TRUE);
            ResetSimulation();
            InvalidateRect(hWnd, nullptr, TRUE);
            return 0;

        case 3:
        {
            const int totalInQueue = GetTotalInQueue();
            if (SaveResultsToDatabase(totalCompleted, totalInQueue, maxQueue, arrivalRate, numKass, simulationHours)) {
                MessageBox(hWnd, L"Результаты сохранены в simulation_results.db.", L"Готово", MB_ICONINFORMATION);
            }
            return 0;
        }

        case 4:
            ShowResultsDialog(hWnd);
            return 0;
        case IDM_EXIT:
            DestroyWindow(hWnd);
            return 0;
        case IDM_ABOUT:
            DialogBox(hInst, MAKEINTRESOURCE(IDD_ABOUTBOX), hWnd, [](HWND hDlg, UINT msg, WPARAM wParam, LPARAM) -> INT_PTR {
                if (msg == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)) {
                    EndDialog(hDlg, LOWORD(wParam));
                    return TRUE;
                }
                return FALSE;
            });
            return 0;
        }
        break;

    case WM_DESTROY:
        finished.store(true);
        simulationRunning.store(false);

        if (simulationThread.joinable()) {
            simulationThread.join();
        }

        if (hHumanBitmap) {
            DeleteObject(hHumanBitmap);
        }

        if (hKasirBitmap) {
            DeleteObject(hKasirBitmap);
        }

        if (hKasaBitmap) {
            DeleteObject(hKasaBitmap);
        }

        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProc(hWnd, message, wParam, lParam);
}

void DrawQueueAndKass(HDC hdc) {
    RECT rect;
    GetClientRect(g_hMainWnd, &rect);

    HDC hdcMemKasa = CreateCompatibleDC(hdc);
    HDC hdcMemKasir = CreateCompatibleDC(hdc);
    HDC hdcMemHuman = CreateCompatibleDC(hdc);

    HGDIOBJ oldKasa = SelectObject(hdcMemKasa, hKasaBitmap);
    HGDIOBJ oldKasir = SelectObject(hdcMemKasir, hKasirBitmap);
    HGDIOBJ oldHuman = SelectObject(hdcMemHuman, hHumanBitmap);

    BITMAP bmKasa = {};
    BITMAP bmKasir = {};
    BITMAP bmHuman = {};
    GetObject(hKasaBitmap, sizeof(bmKasa), &bmKasa);
    GetObject(hKasirBitmap, sizeof(bmKasir), &bmKasir);
    GetObject(hHumanBitmap, sizeof(bmHuman), &bmHuman);

    const int panelRight = 12 + 360;
    const int contentLeft = panelRight + 36;
    const int startY = 94;
    const int elementWidth = 34;
    const int elementHeight = 50;
    const int queueGap = 4;
    const int availableWidthRaw = static_cast<int>(rect.right) - contentLeft - 24;
    const int availableWidth = (availableWidthRaw > 260) ? availableWidthRaw : 260;

    const int kassCount = (numKass > 1) ? numKass : 1;
    const int idealSlotWidth = availableWidth / kassCount;
    const int slotWidth = (idealSlotWidth < 118) ? 118 : ((idealSlotWidth > 150) ? 150 : idealSlotWidth);

    SetBkMode(hdc, TRANSPARENT);

    for (int i = 0; i < numKass; ++i) {
        const int slotLeft = contentLeft + i * slotWidth;
        const int x = slotLeft + 6;

        StretchBlt(hdc, x, startY, elementWidth, elementHeight, hdcMemKasir, 0, 0, bmKasir.bmWidth, bmKasir.bmHeight, SRCCOPY);
        StretchBlt(hdc, x + elementWidth + 6, startY, elementWidth, elementHeight, hdcMemKasa, 0, 0, bmKasa.bmWidth, bmKasa.bmHeight, SRCCOPY);

        const int serviceX = x + (elementWidth + 6) * 2;
        if (kas[i] > currentTime) {
            StretchBlt(hdc, serviceX, startY, elementWidth, elementHeight, hdcMemHuman, 0, 0, bmHuman.bmWidth, bmHuman.bmHeight, SRCCOPY);
        }

        const int queueStartX = serviceX;
        const int queueStartY = startY + elementHeight + 14;

        for (size_t j = 0; j < queues[i].size(); ++j) {
            StretchBlt(
                hdc,
                queueStartX,
                queueStartY + static_cast<int>(j) * (bmHuman.bmHeight + queueGap),
                bmHuman.bmWidth,
                bmHuman.bmHeight,
                hdcMemHuman,
                0,
                0,
                bmHuman.bmWidth,
                bmHuman.bmHeight,
                SRCCOPY
            );
        }

        std::wstring cashDeskLabel = L"Касса " + std::to_wstring(i + 1);
        SIZE labelSize{};
        GetTextExtentPoint32W(hdc, cashDeskLabel.c_str(), static_cast<int>(cashDeskLabel.size()), &labelSize);
        const int labelX = slotLeft + (slotWidth - labelSize.cx) / 2;
        TextOutW(hdc, labelX, startY - 24, cashDeskLabel.c_str(), static_cast<int>(cashDeskLabel.size()));
    }

    SelectObject(hdcMemKasa, oldKasa);
    SelectObject(hdcMemKasir, oldKasir);
    SelectObject(hdcMemHuman, oldHuman);

    DeleteDC(hdcMemKasa);
    DeleteDC(hdcMemKasir);
    DeleteDC(hdcMemHuman);
}

void DrawIdleHint(HDC hdc) {
    SetBkMode(hdc, TRANSPARENT);

    const int contentLeft = 12 + 360 + 36;
    const std::wstring title = L"Имитационная модель работы супермаркета";
    const std::wstring subtitle = L"Введите параметры слева и запустите моделирование.";

    TextOutW(hdc, contentLeft, 28, title.c_str(), static_cast<int>(title.size()));
    TextOutW(hdc, contentLeft, 58, subtitle.c_str(), static_cast<int>(subtitle.size()));
}

void DrawRunningInfo(HDC hdc) {
    SetBkMode(hdc, TRANSPARENT);

    const int contentLeft = 12 + 360 + 36;

    std::wstringstream ss;
    ss << L"Время: " << FormatDouble(std::min(currentTime, simulationHours), 2) << L" / " << FormatDouble(simulationHours, 2) << L" ч"
       << L"   |   Поступило: " << totalArrived
       << L"   |   Обработано: " << totalCompleted
       << L"   |   В очереди: " << GetTotalInQueue();

    const std::wstring line = ss.str();
    TextOutW(hdc, contentLeft, 28, line.c_str(), static_cast<int>(line.size()));
}

void DrawTextInfo(HDC hdc) {
    SetBkMode(hdc, TRANSPARENT);

    std::wstringstream ss;
    ss << L"Итоги моделирования\n"
       << L"Обработано заявок: " << totalCompleted << L"\n"
       << L"Осталось в очередях: " << GetTotalInQueue() << L"\n"
       << L"В обслуживании к концу: " << GetCustomersInService() << L"\n"
       << L"Максимальная очередь: " << maxQueue << L"\n"
       << L"Средняя длина очереди: " << FormatDouble(GetAverageQueueLength(), 2) << L"\n"
       << L"Средняя загрузка касс: " << FormatDouble(GetBusyRatio() * 100.0, 1) << L"%\n"
       << L"Параметры: λ=" << FormatDouble(arrivalRate, 2)
       << L", касс=" << numKass
       << L", время=" << FormatDouble(simulationHours, 2) << L" ч";

    RECT infoRect = { 24, 356, 344, 560 };
    DrawTextW(hdc, ss.str().c_str(), -1, &infoRect, DT_LEFT | DT_TOP | DT_WORDBREAK);
    Rectangle(hdc, infoRect.left - 10, infoRect.top - 10, infoRect.right + 10, infoRect.bottom + 10);
}

void ResetSimulation() {
    currentTime = 0.0;
    totalArrived = 0;
    totalCompleted = 0;
    maxQueue = 0;
    queues.assign(numKass, {});
    queueHistory.clear();
    cashierBusyTime.assign(numKass, 0.0);

    for (int i = 0; i < 20; ++i) {
        kas[i] = 0.0;
    }
}

bool UpdateParamsFromInputs(HWND hWnd) {
    wchar_t buffer[64] = {};
    double inputLambda = 0.0;
    int inputKassCount = 0;
    double inputSimTime = 0.0;

    GetWindowText(hLambda, buffer, 64);
    if (swscanf_s(buffer, L"%lf", &inputLambda) != 1 || inputLambda <= 0.0 || inputLambda > 1000.0) {
        MessageBox(hWnd, L"Введите корректную лямбду в диапазоне от 0 до 1000.", L"Ошибка", MB_ICONERROR);
        return false;
    }

    GetWindowText(hKassCount, buffer, 64);
    if (swscanf_s(buffer, L"%d", &inputKassCount) != 1 || inputKassCount <= 0 || inputKassCount > 20) {
        MessageBox(hWnd, L"Введите количество касс от 1 до 20.", L"Ошибка", MB_ICONERROR);
        return false;
    }

    GetWindowText(hSimTime, buffer, 64);
    if (swscanf_s(buffer, L"%lf", &inputSimTime) != 1 || inputSimTime <= 0.0 || inputSimTime > 24.0) {
        MessageBox(hWnd, L"Введите время моделирования от 0 до 24 часов.", L"Ошибка", MB_ICONERROR);
        return false;
    }

    arrivalRate = inputLambda;
    numKass = inputKassCount;
    simulationHours = inputSimTime;
    return true;
}

void DrawStatisticsGraph(HDC hdc, const RECT& rect) {
    const int panelRight = 12 + 360;
    const int left = panelRight + 58;
    const int top = 96;
    const int rightPadding = 110;
    const int bottomPadding = 92;

    const int graphWidth = rect.right - left - rightPadding;
    const int graphHeight = rect.bottom - top - bottomPadding;

    if (graphWidth <= 0 || graphHeight <= 0) {
        return;
    }

    SetBkMode(hdc, TRANSPARENT);
    Rectangle(hdc, left, top, left + graphWidth, top + graphHeight);

    SIZE textSize{};

    const std::wstring title = L"Динамика длины очереди";
    GetTextExtentPoint32W(hdc, title.c_str(), static_cast<int>(title.size()), &textSize);
    TextOutW(hdc, left + (graphWidth - textSize.cx) / 2, top - 32, title.c_str(), static_cast<int>(title.size()));

    const std::wstring yAxisTitle = L"Очередь";
    TextOutW(hdc, left + 10, top + 8, yAxisTitle.c_str(), static_cast<int>(yAxisTitle.size()));

    if (queueHistory.empty()) {
        const std::wstring message = L"Нет данных для построения графика.";
        TextOutW(hdc, left + 20, top + 40, message.c_str(), static_cast<int>(message.size()));
        return;
    }

    const int maxValue = std::max(1, *std::max_element(queueHistory.begin(), queueHistory.end()));
    const double yScale = static_cast<double>(graphHeight) / static_cast<double>(maxValue);
    const double xStep = queueHistory.size() > 1 ? static_cast<double>(graphWidth) / static_cast<double>(queueHistory.size() - 1) : 0.0;

    HPEN hGridPen = CreatePen(PS_DOT, 1, RGB(200, 200, 200));
    HPEN hGraphPen = CreatePen(PS_SOLID, 2, RGB(0, 90, 180));
    HBRUSH hAreaBrush = CreateSolidBrush(RGB(235, 243, 255));

    HGDIOBJ oldPen = SelectObject(hdc, hGridPen);
    HGDIOBJ oldBrush = SelectObject(hdc, hAreaBrush);

    for (int i = 1; i <= maxValue; ++i) {
        const int y = top + graphHeight - static_cast<int>(std::round(graphHeight * (static_cast<double>(i) / maxValue)));
        MoveToEx(hdc, left, y, nullptr);
        LineTo(hdc, left + graphWidth, y);

        const std::wstring label = std::to_wstring(i);
        GetTextExtentPoint32W(hdc, label.c_str(), static_cast<int>(label.size()), &textSize);
        TextOutW(hdc, left - textSize.cx - 10, y - textSize.cy / 2, label.c_str(), static_cast<int>(label.size()));
    }

    std::vector<POINT> polygon(queueHistory.size() + 2);
    for (size_t i = 0; i < queueHistory.size(); ++i) {
        polygon[i].x = left + static_cast<int>(std::round(i * xStep));
        polygon[i].y = top + graphHeight - static_cast<int>(std::round(queueHistory[i] * yScale));
    }
    polygon[queueHistory.size()].x = left + graphWidth;
    polygon[queueHistory.size()].y = top + graphHeight;
    polygon[queueHistory.size() + 1].x = left;
    polygon[queueHistory.size() + 1].y = top + graphHeight;
    Polygon(hdc, polygon.data(), static_cast<int>(polygon.size()));

    SelectObject(hdc, hGraphPen);
    for (size_t i = 1; i < queueHistory.size(); ++i) {
        const int x1 = left + static_cast<int>(std::round((i - 1) * xStep));
        const int y1 = top + graphHeight - static_cast<int>(std::round(queueHistory[i - 1] * yScale));
        const int x2 = left + static_cast<int>(std::round(i * xStep));
        const int y2 = top + graphHeight - static_cast<int>(std::round(queueHistory[i] * yScale));

        MoveToEx(hdc, x1, y1, nullptr);
        LineTo(hdc, x2, y2);
    }

    const int wholeHours = static_cast<int>(std::ceil(simulationHours));
    for (int hour = 0; hour <= wholeHours; ++hour) {
        const double ratio = simulationHours > 0.0 ? std::min(1.0, hour / simulationHours) : 0.0;
        const int x = left + static_cast<int>(std::round(ratio * graphWidth));
        MoveToEx(hdc, x, top + graphHeight, nullptr);
        LineTo(hdc, x, top + graphHeight + 6);

        const std::wstring label = std::to_wstring(hour) + L" ч";
        GetTextExtentPoint32W(hdc, label.c_str(), static_cast<int>(label.size()), &textSize);

        int labelX = x - textSize.cx / 2;
        if (labelX < left) {
            labelX = left;
        }
        if (labelX + textSize.cx > left + graphWidth - 4) {
            labelX = left + graphWidth - textSize.cx - 4;
        }

        TextOutW(hdc, labelX, top + graphHeight + 12, label.c_str(), static_cast<int>(label.size()));
    }

    const std::wstring xAxisTitle = L"Время";
    GetTextExtentPoint32W(hdc, xAxisTitle.c_str(), static_cast<int>(xAxisTitle.size()), &textSize);
    TextOutW(hdc, left + graphWidth + 18, top + graphHeight + 12, xAxisTitle.c_str(), static_cast<int>(xAxisTitle.size()));

    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);

    DeleteObject(hGridPen);
    DeleteObject(hGraphPen);
    DeleteObject(hAreaBrush);
}

int GetTotalInQueue() {
    int total = 0;
    for (const auto& queue : queues) {
        total += static_cast<int>(queue.size());
    }
    return total;
}

int GetCustomersInService() {
    int count = 0;
    for (int i = 0; i < numKass; ++i) {
        if (kas[i] > currentTime) {
            ++count;
        }
    }
    return count;
}

int FindIdleCashier() {
    for (int i = 0; i < numKass; ++i) {
        if (kas[i] <= currentTime) {
            return i;
        }
    }
    return -1;
}

int FindShortestQueue() {
    int index = 0;
    for (int i = 1; i < numKass; ++i) {
        if (queues[i].size() < queues[index].size()) {
            index = i;
        }
    }
    return index;
}

double GetAverageQueueLength() {
    if (queueHistory.empty()) {
        return 0.0;
    }

    double total = 0.0;
    for (int value : queueHistory) {
        total += value;
    }
    return total / static_cast<double>(queueHistory.size());
}

double GetBusyRatio() {
    if (numKass <= 0 || simulationHours <= 0.0) {
        return 0.0;
    }

    double totalBusy = 0.0;
    for (double busy : cashierBusyTime) {
        totalBusy += busy;
    }

    const double capacity = static_cast<double>(numKass) * simulationHours;
    if (capacity <= 0.0) {
        return 0.0;
    }

    return std::min(1.0, totalBusy / capacity);
}

std::wstring FormatDouble(double value, int precision) {
    std::wstringstream stream;
    stream << std::fixed << std::setprecision(precision) << value;
    return stream.str();
}
