#include "game/state/city/economyinfo.h"
#include "game/state/gamestate.h"
#include "library/xorshift.h"
#include <algorithm>

namespace OpenApoc
{

// The weekly market, as in the original game (UFO2P.EXE 0x96a20 for stock, 0x96b80 for prices,
// both called from the weekly finances at 0x94cc9). Each item's record holds the week it becomes
// available (0 for items X-COM makes), base price, minimum and maximum stock, current price and
// current stock.
bool EconomyInfo::update(GameState &state, const bool)
{
	if (currentPrice == 0)
	{
		currentPrice = basePrice;
	}
	const int week = static_cast<int>(state.gameTime.getWeek());

	// Stock (0x96ab0). Items on sale restock to a random level up to their average stock plus what
	// is left, kept between the minimum and maximum
	if (weekAvailable > 0 && weekAvailable <= week)
	{
		const int previousStock = currentStock;
		const int averageStock = (minStock + maxStock) / 2;
		currentStock = randBoundsInclusive(state.rng, 0, averageStock + currentStock);
		currentStock = std::max(minStock, std::min(maxStock, currentStock));
		lastStock += currentStock - previousStock;
	}
	// Items with no minimum stock (what X-COM sells to the market) sell off: 1/8 every week, then
	// 1/5 more on a roll above 40 and 1/3 more on a roll above 70
	if (currentStock != 0 && minStock == 0)
	{
		currentStock -= currentStock / 8;
		const int roll = randBoundsInclusive(state.rng, 0, 100);
		if (roll > 40)
		{
			currentStock -= currentStock / 5;
		}
		if (roll > 70)
		{
			currentStock -= currentStock / 3;
		}
	}

	// Price (0x96c10)
	int percent = 100;
	if (weekAvailable != 0)
	{
		// Items on sale: up to 3% dearer when stock is short of the average, cheaper when above
		if (minStock > 0)
		{
			const int averageStock = (minStock + maxStock) / 2;
			if (averageStock > currentStock)
			{
				percent = 100 + std::min(averageStock - currentStock, 3);
			}
			else if (averageStock < currentStock)
			{
				percent = 100 - std::min(currentStock - averageStock, 3);
			}
		}
	}
	else
	{
		// Items X-COM makes only get cheaper, the more of them the market holds
		int drop = 0;
		if (maxStock / 2 <= currentStock)
		{
			drop = 3 + randBoundsInclusive(state.rng, 0, 2);
		}
		if (maxStock <= currentStock)
		{
			drop = 5 + randBoundsInclusive(state.rng, 0, 5);
		}
		if (2 * maxStock <= currentStock)
		{
			drop = 10 + randBoundsInclusive(state.rng, 0, 5);
		}
		percent = 100 - drop;
	}
	currentPrice = currentPrice * percent / 100;
	// Never below half or above twice the base price
	currentPrice = std::max(currentPrice, basePrice / 2);
	currentPrice = std::min(currentPrice, basePrice * 2);

	return week != 1 && week == weekAvailable;
}
} // namespace OpenApoc
