namespace Connect4Client;

public class RoomItem
{
    public string Id { get; set; } = "";
    public string Name { get; set; } = "";
    public string Players { get; set; } = "";

    public override string ToString()
    {
        return $"{Name} ({Players}/2)";
    }
}
