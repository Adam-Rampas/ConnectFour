using Avalonia.Controls;
using Avalonia.Controls.Shapes;
using Avalonia.Media;
using Avalonia.Controls.Primitives;

namespace Connect4Client;

public sealed class GameBoardView
{
    private readonly UniformGrid _grid;
    private readonly Ellipse[,] _cells = new Ellipse[6, 7];

    public GameBoardView(UniformGrid grid)
    {
        _grid = grid;
    }

    public void Create()
    {
        _grid.Children.Clear();
        for(int row = 0; row < 6; row++)
        {
            for(int column = 0; column < 7; column++)
            {
                var cell = new Ellipse
                {
                    Width = 50,
                    Height = 50,
                    Fill = SolidColorBrush.Parse("#313244"),
                    Stroke = SolidColorBrush.Parse("Black"),
                    StrokeThickness = 2,
                    Margin = new Avalonia.Thickness(5)
                };
                _cells[row, column] = cell;
                _grid.Children.Add(cell);
            }
        }
    }

    public void Render(string board)
    {
        Create();
        for(int row = 0; row < 6; row++)
        {
            for(int column = 0; column < 7; column++)
            {
                int index = row * 7 + column;
                if(index >= board.Length)
                    continue;

                _cells[row, column].Fill = SolidColorBrush.Parse(
                    board[index] == '1' ? "#F38BA8" :
                    board[index] == '2' ? "#F9E2AF" : "#313244");
            }
        }
    }

    public bool Drop(int column, bool isRed)
    {
        if(column is < 0 or >= 7)
            return false;

        var color = SolidColorBrush.Parse(isRed ? "#F38BA8" : "#F9E2AF");
        var emptyColor = Color.Parse("#313244");
        for(int row = 5; row >= 0; row--)
        {
            if(_cells[row, column].Fill is SolidColorBrush brush &&
               brush.Color == emptyColor)
            {
                _cells[row, column].Fill = color;
                return true;
            }
        }
        return false;
    }
}
