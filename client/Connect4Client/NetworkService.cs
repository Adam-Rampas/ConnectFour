using System;
using System.Net.Sockets;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

namespace Connect4Client;

public class NetworkService
{
    private TcpClient? _client;
    private NetworkStream? _stream;
    private CancellationTokenSource? _cts;
    private int _connectionId;
    private readonly SemaphoreSlim _sendLock = new(1, 1);

    public event Action<string>? OnMessageReceived;
    public event Action? OnDisconnected;

    public bool IsConnected => _client?.Connected ?? false;

    public async Task<bool> ConnectAsync(string host, int port)
    {
        Disconnect();

        var client = new TcpClient();
        try
        {
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(3));
            await client.ConnectAsync(host, port, timeout.Token);
        }
        catch (SocketException)
        {
            client.Dispose();
            return false;
        }
        catch (OperationCanceledException)
        {
            client.Dispose();
            return false;
        }
        catch (ArgumentException)
        {
            client.Dispose();
            return false;
        }

        _client = client;
        _stream = client.GetStream();
        _cts = new CancellationTokenSource();
        int connectionId = ++_connectionId;
        NetworkStream stream = _stream;
        CancellationToken receiveToken = _cts.Token;

        _ = Task.Run(() => ReceiveLoopAsync(stream, receiveToken, connectionId));
        return true;
    }

    public async Task SendAsync(string message)
    {
        await _sendLock.WaitAsync();
        try
        {
            if (_stream == null || !IsConnected) return;

            if (!message.EndsWith("\n")) message += "\n";
            byte[] bytes = Encoding.UTF8.GetBytes(message);
            await _stream.WriteAsync(bytes, 0, bytes.Length);
        }
        catch
        {
            Disconnect();
            OnDisconnected?.Invoke();
        }
        finally
        {
            _sendLock.Release();
        }
    }

    private async Task ReceiveLoopAsync(NetworkStream stream, CancellationToken token, int connectionId)
    {
        byte[] buffer = new byte[2048];
        char[] chars = new char[2048];
        StringBuilder sb = new();
        Decoder decoder = Encoding.UTF8.GetDecoder();

        try
        {
            while (!token.IsCancellationRequested)
            {
                int bytesRead = await stream.ReadAsync(buffer, 0, buffer.Length, token);
                if (bytesRead == 0) break;

                int charCount = decoder.GetChars(buffer, 0, bytesRead, chars, 0, false);
                sb.Append(chars, 0, charCount);

                string content = sb.ToString();
                int newlineIdx;
                while ((newlineIdx = content.IndexOf('\n')) >= 0)
                {
                    string line = content.Substring(0, newlineIdx).TrimEnd('\r');
                    content = content.Substring(newlineIdx + 1);
                    OnMessageReceived?.Invoke(line);
                }

                sb.Clear();
                sb.Append(content);
            }
        }
        catch
        {
        }
        finally
        {
            if(connectionId == _connectionId)
            {
                Disconnect();
                OnDisconnected?.Invoke();
            }
        }
    }

    public void Disconnect()
    {
        _connectionId++;
        _cts?.Cancel();
        _stream?.Dispose();
        _client?.Dispose();
        _stream = null;
        _client = null;
    }
}