using System;
using System.Threading.Tasks;
using Avalonia.Controls;
using Avalonia.Controls.Shapes;
using Avalonia.Interactivity;
using Avalonia.Media;
using Avalonia.Threading;


namespace Connect4Client;

public partial class MainWindow : Window
{

    private readonly NetworkService _network = new();
    private GameBoardView? _boardView;
    private string serverIp = "127.0.0.1";
    private int serverPort = 10000;
    private bool _isMyTurn = false;
    private bool _isPlayerOne;
    private bool isReconnecting = false;
    private bool isInGame = false;
    private string token = "";
    private DateTime lastPingTime = DateTime.Now;
    private DispatcherTimer? timer;
    private DispatcherTimer? reconnectTimer;
    private DateTime reconnectDeadline;
    private bool reconnectAttemptRunning;
    private bool _isClosing;
    private bool _movePending;


    public MainWindow()
    {
        InitializeComponent();
        _boardView = new GameBoardView(BoardGrid);

        _network.OnMessageReceived += HandleServerMessage;
        _network.OnDisconnected += HandleServerDisconnect;
        
        PingPong();
    }

    private void SetStatus(string text, string color)
    {
        TxtStatus.Foreground = SolidColorBrush.Parse(color);
        TxtStatus.Text = text;
    }

    private void ShowLobby()
    {
        PanelLogin.IsVisible = false;
        PanelWaiting.IsVisible = false;
        PanelGame.IsVisible = false;
        OverlayGameOver.IsVisible = false;
        DialogCreateRoom.IsVisible = false;
        OverlayReconnect.IsVisible = false;
        PanelLobby.IsVisible = true;
    }

    private void ShowGame()
    {
        PanelLogin.IsVisible = false;
        PanelLobby.IsVisible = false;
        PanelWaiting.IsVisible = false;
        OverlayReconnect.IsVisible = false;
        OverlayGameOver.IsVisible = false;
        PanelGame.IsVisible = true;
    }

    private void ResetGameView()
    {
        isInGame = false;
        _isMyTurn = false;
        _movePending = false;
        GridDropButtons.IsEnabled = false;
    }

    private static bool IsCommand(string[] parts, string command, int minimumLength)
    {
        return parts.Length >= minimumLength && parts[0] == command;
    }

    private static bool IsOk(string[] parts, string operation)
    {
        return parts.Length > 1 && parts[0] == "OK" && parts[1] == operation;
    }

    private static bool TryParseColumn(string[] parts, int index, out int column)
    {
        return int.TryParse(parts.Length > index ? parts[index] : null, out column) && column is >= 0 and < 7;
    }

    private void ShowGameOver(string result)
    {
        ResetGameView();

        if(result == "WIN"){
            SetStatus("Vyhrál jsi!", "Green");
            TxtGameOverResult.Foreground = SolidColorBrush.Parse("#A6E3A1");
            TxtGameOverResult.Text = "VYHRÁL JSI!";
        }
        else if(result == "LOSS"){
            SetStatus("Prohrál jsi!", "Red");
            TxtGameOverResult.Foreground = SolidColorBrush.Parse("#F38BA8");
            TxtGameOverResult.Text = "PROHRÁL JSI!";
        }
        else{
            SetStatus("Remíza!", "Gray");
            TxtGameOverResult.Foreground = SolidColorBrush.Parse("#CDD6F4");
            TxtGameOverResult.Text = "REMÍZA";
        }

        OverlayGameOver.IsVisible = true;
    }

    private async void BtnConnect_Click(object? sender, RoutedEventArgs e){
        serverIp = TxtIp.Text?.Trim() ?? "127.0.0.1";
        if(!int.TryParse(TxtPort.Text?.Trim(), out serverPort) || serverPort is < 1 or > 65535){
            SetStatus("Port musí být číslo v rozsahu 1 až 65535.", "Red");
            return;
        }
        string nick = TxtNick.Text?.Trim() ?? "Player";
        if(nick.Length == 0 || nick.Contains(' '))
        {
            SetStatus("Přezdívka nesmí obsahovat mezery.", "Red");
            return;
        }

        SetStatus("Connecting...", "Blue");
        BtnConnect.IsEnabled = false;

        bool connected = await _network.ConnectAsync(serverIp, serverPort);
        if(!connected){
            SetStatus("Failed to connect to server.", "Red");
            BtnConnect.IsEnabled = true;
            return;
        }

        lastPingTime = DateTime.Now;
        await _network.SendAsync($"LOGIN {nick}");
    }

    private async void BtnRefresh_Click(object? sender, RoutedEventArgs e){
        await _network.SendAsync("ROOMLIST");
    }

    public void BtnOpenCreateDialog_Click(object? sender, RoutedEventArgs e)
    {
        TxtCreateRoomError.IsVisible = false;
        DialogCreateRoom.IsVisible = true;
    }

    private async void BtnJoin_Click(object? sender, RoutedEventArgs e){
        if(ListRooms.SelectedItem is RoomItem selectedRoom){
            await _network.SendAsync($"ROOM_JOIN {selectedRoom.Id}");
        }
    }

     public async void BtnConfirmCreate_Click(object? sender, RoutedEventArgs e)
    {
        string name = TxtNewRoomName.Text?.Trim() ?? "Hra";
         if(name.Length == 0 || name.Contains(' '))
         {
             TxtCreateRoomError.Text = "Název místnosti nesmí obsahovat mezery.";
             TxtCreateRoomError.IsVisible = true;
             return;
         }

         TxtCreateRoomError.IsVisible = false;
         DialogCreateRoom.IsVisible = false;
        await _network.SendAsync($"ROOM_CREATE {name}");
    }

    public void BtnCancelCreate_Click(object? sender, RoutedEventArgs e)
    {
        DialogCreateRoom.IsVisible = false;
    }

    public async void BtnLeave_Click(object? sender, RoutedEventArgs e)
    {
        StopReconnect();
        ResetGameView();
        ShowLobby();

        await _network.SendAsync("ROOM_LEAVE");
        await _network.SendAsync("ROOMLIST");
    }

    public async void BtnDrop_Click(object? sender, RoutedEventArgs e)
    {
        if(!_isMyTurn || _movePending){
            return;
        }
        if(sender is Button btn && btn.Tag is string colStr){
            if(!int.TryParse(colStr, out int col) || col is < 0 or >= 7){
                return;
            }
            _movePending = true;
            await _network.SendAsync($"MOVE {colStr}");
        }
    }

    private void HandleServerMessage(string message){
        Dispatcher.UIThread.Post(() =>
        {
            lastPingTime = DateTime.Now;
            if(message.Trim() == "PONG"){
                return;
            }

            string[] parts = message.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            if(parts.Length == 0){
                return;
            }
            // Pokud server odpověděl na LOGIN
            if (IsOk(parts, "LOGIN"))
            {
                if(parts.Length > 3){
                    token = parts[3];
                }   

                ShowLobby();
                TxtUser.Text = $"Úspěšně přihlášen jako: {TxtNick.Text}!";
                _ = _network.SendAsync("ROOMLIST");
            }
            else if(IsOk(parts, "RECONNECT"))
            {
                isReconnecting = false;
                _movePending = false;
                reconnectTimer?.Stop();
                reconnectTimer = null;
                isInGame = true;
                ShowGame();

                if(parts.Length >= 5)
                {
                    string turnStr = parts[3];
                    string boardStr = parts[4];
                    _boardView?.Render(boardStr);
                    SetTurn(turnStr == "ME");
                }
            }
            else if(IsOk(parts, "ROOMLIST"))
            {
                ListRooms.Items.Clear();
                for(int i = 2; i < parts.Length; i++)
                {
                    var roomParts = parts[i].Split(':');
                    if(roomParts.Length >= 2){
                        ListRooms.Items.Add(new RoomItem
                        {
                            Id = roomParts[0],
                            Name = roomParts[1],
                            Players = roomParts.Length > 2 ? roomParts[2] : "1"
                        });
                    }
                }
            }
            else if(IsOk(parts, "ROOM_CREATE"))
            {
                PanelLobby.IsVisible = false;
                PanelWaiting.IsVisible = true;
            }
            else if(IsOk(parts, "ROOM_LEAVE")){
                ResetGameView();
                ShowLobby();
                _ = _network.SendAsync("ROOMLIST");
            }
            else if(IsOk(parts, "MOVE")){
                if(TryParseColumn(parts, 2, out int col))
                {
                    if(_boardView?.Drop(col, _isPlayerOne) == true)
                    {
                        _movePending = false;
                        SetTurn(false);
                    }
                }
            }
            else if(IsCommand(parts, "EVT", 2) && parts[1] == "GAME_START"){
                if(parts.Length < 4)
                {
                    return;
                }
                isInGame = true;
                _movePending = false;
                string opponentNick = parts[2];
                _isPlayerOne = parts[3] == "YOU";
                ShowGame();

                _boardView?.Create();
                TxtMyColor.Text = _isPlayerOne ? "Ty: ČERVENÝ" : "Ty: ŽLUTÝ";
                TxtMyColor.Foreground = SolidColorBrush.Parse(_isPlayerOne ? "#F38BA8" : "#F9E2AF");
                TxtOpponent.Text = $"Soupeř: {opponentNick}";
                SetTurn(_isPlayerOne);
            }
            else if(IsCommand(parts, "EVT", 2) && parts[1] == "OPPONENT_MOVE"){
                if(TryParseColumn(parts, 2, out int col))
                {
                    if(_boardView?.Drop(col, !_isPlayerOne) == true)
                    {
                        SetTurn(true);
                    }
                }
            }
            else if(IsCommand(parts, "EVT", 2) && parts[1] == "OPPONENT_DISCONNECTED")
            {
                TxtTurnStatus.Foreground = SolidColorBrush.Parse("#F38BA8");
                TxtTurnStatus.Text = "SOUPEŘ SE ODPOJIL! (Čeká se 30 s)";
                GridDropButtons.IsEnabled = false;
            }
            else if(IsCommand(parts, "EVT", 2) && parts[1] == "OPPONENT_RECONNECTED")
            {
                SetTurn(_isMyTurn);
            }
            else if(IsCommand(parts, "EVT", 3) && parts[1] == "GAME_OVER"){
                if(parts.Length < 3)
                {
                    return;
                }
                ShowGameOver(parts[2]);
            }
            else if (parts[0] == "ERR")
            {
                _movePending = false;
                TxtStatus.Foreground = SolidColorBrush.Parse("#F38BA8");
                TxtStatus.Text = $"Chyba: {message}";
                BtnConnect.IsEnabled = true;
                if(PanelLogin.IsVisible && !isInGame && !isReconnecting)
                {
                    _network.Disconnect();
                }
                if(parts.Length >= 2 && (parts[1] == "INVALID_TOKEN" || parts[1] == "GAME_EXPIRED"))
                {
                    GoToLobbyAfterReconnectTimeout();
                }

            }
            else{
                TxtStatus.Foreground = SolidColorBrush.Parse("#F38BA8");
                TxtStatus.Text = $"Neznámá zpráva od serveru ";
                _network.Disconnect();
                HandleServerDisconnect();
            }
        });
    }

    private void HandleServerDisconnect(){
        Dispatcher.UIThread.Post(() =>
        {
            if(_isClosing)
            {
                return;
            }
            if(isReconnecting)
            {
                return;
            }
            if(isInGame && !string.IsNullOrEmpty(token) && !isReconnecting){
                _ = ReconnectToGame();
                return;
            }
            PanelLogin.IsVisible = true;
            PanelLobby.IsVisible = false;
            PanelGame.IsVisible = false;
            PanelWaiting.IsVisible = false;
            DialogCreateRoom.IsVisible = false;
            SetStatus("Spojení se serverem bylo ztraceno.", "Red");
            BtnConnect.IsEnabled = true;
        });
    }

    private async Task ReconnectToGame(){
        if(_isClosing)
        {
            return;
        }
        isReconnecting = true;
        OverlayReconnect.IsVisible = true;
        PanelGame.IsVisible = true;
        reconnectDeadline = DateTime.Now.AddSeconds(30);
        reconnectAttemptRunning = false;

        reconnectTimer?.Stop();
        reconnectTimer = new DispatcherTimer
        {
            Interval = TimeSpan.FromSeconds(1)
        };
        reconnectTimer.Tick += async (sender, e) =>
        {
            if(!isReconnecting)
            {
                reconnectTimer?.Stop();
                return;
            }
            if(DateTime.Now >= reconnectDeadline)
            {
                GoToLobbyAfterReconnectTimeout();
                return;
            }

            int remaining = (int)(reconnectDeadline - DateTime.Now).TotalSeconds;
            TxtReconnectStatus.Text = $"Pokus o znovupřipojení...\nZbývá {remaining} s";

            await TryReconnectOnce();

        };
        reconnectTimer.Start();
        await TryReconnectOnce();

        
    }

    private async Task TryReconnectOnce()
    {
        if(_isClosing || reconnectAttemptRunning || !isReconnecting)
        {
            return;
        }

        reconnectAttemptRunning = true;
        try
        {
            bool connected = await _network.ConnectAsync(serverIp, serverPort);
            if(connected)
            {
                if(_isClosing || !isReconnecting || DateTime.Now >= reconnectDeadline)
                {
                    _network.Disconnect();
                    return;
                }

                lastPingTime = DateTime.Now;
                await _network.SendAsync($"RECONNECT {token}");
            }
        }
        finally
        {
            reconnectAttemptRunning = false;
        }
    }

    private void GoToLobbyAfterReconnectTimeout()
    {
        StopReconnect();
        ResetGameView();
        if(_network.IsConnected)
        {
            ShowLobby();
            _ = _network.SendAsync("ROOMLIST");
        }
        else
        {
            PanelLogin.IsVisible = true;
            PanelLobby.IsVisible = false;
            PanelGame.IsVisible = false;
            PanelWaiting.IsVisible = false;
            SetStatus("Spojení se serverem (30s) bylo ztraceno.", "Red");
            BtnConnect.IsEnabled = true;
        }
    }

    private void StopReconnect()
    {
        isReconnecting = false;
        reconnectAttemptRunning = false;
        reconnectTimer?.Stop();
        reconnectTimer = null;
        OverlayReconnect.IsVisible = false;
    }

    private void SetTurn(bool isMyTurn){
        _isMyTurn = isMyTurn;
        GridDropButtons.IsEnabled = isMyTurn;
        if(isMyTurn){
            TxtTurnStatus.Foreground = SolidColorBrush.Parse("#A6E3A1");
            TxtTurnStatus.Text = "JSI NA TAHU";
        } else {
            TxtTurnStatus.Foreground = SolidColorBrush.Parse("#F9E2AF");
            TxtTurnStatus.Text = "ČEKÁŠ NA SOUPEŘE";
        }
    }

    private void PingPong(){
        timer = new DispatcherTimer();
        timer.Interval = TimeSpan.FromSeconds(3);
        timer.Tick += async(sender, e) =>
        {
            if(_isClosing){
                timer?.Stop();
                return;
            }
            if(!_network.IsConnected || isReconnecting){
                return;
            }

            if((DateTime.Now - lastPingTime).TotalSeconds > 12){
                _network.Disconnect();
                HandleServerDisconnect();
                return;
            }

            await _network.SendAsync("PING");
        };

        timer.Start();
    }

    protected override void OnClosing(WindowClosingEventArgs e)
    {
        _isClosing = true;
        StopReconnect();
        base.OnClosing(e);
    }

    protected override void OnClosed(EventArgs e)
    {
        timer?.Stop();
        timer = null;
        reconnectTimer?.Stop();
        reconnectTimer = null;

        _network.OnMessageReceived -= HandleServerMessage;
        _network.OnDisconnected -= HandleServerDisconnect;
        _network.Disconnect();

        base.OnClosed(e);
    }
}