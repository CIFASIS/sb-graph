/**
 This file is part of Set--Based Graph Library.

 SBG Library is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 SBG Library is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with SBG Library.  If not, see <http://www.gnu.org/licenses/>.

 ******************************************************************************/

#include "weighted_sb_graph.hpp"

using namespace std;

namespace SBG {

namespace LIB {

WeightedSBGraph::WeightedSBGraph(WeightedSBGraph& graph)
    : _V(graph._V),
      _Vmap(graph._Vmap),
      _E(graph._E),
      _map1(graph._map1),
      _map2(graph._map2),
      _Emap(graph._Emap),
      _node_weights(graph._node_weights),
      _edge_costs(graph._edge_costs)
{
}

WeightedSBGraph::WeightedSBGraph(WeightedSBGraph&& graph)
    : _V(std::move(graph._V)),
      _Vmap(std::move(graph._Vmap)),
      _E(std::move(graph._E)),
      _map1(std::move(graph._map1)),
      _map2(std::move(graph._map2)),
      _Emap(std::move(graph._Emap)),
      _node_weights(std::move(graph._node_weights)),
      _edge_costs(std::move(graph._edge_costs))
{
}

WeightedSBGraph::WeightedSBGraph(const Set& V, const PWMap& Vmap, const PWMap& map1, const PWMap& map2, const PWMap& Emap)
    : _V(V), _Vmap(Vmap), _E(map1.domain().intersection(map2.domain())), _map1(map1), _map2(map2), _Emap(Emap)
{
}

WeightedSBGraph::~WeightedSBGraph() = default;

const Set& WeightedSBGraph::V() const { return _V; }

const PWMap& WeightedSBGraph::Vmap() const { return _Vmap; }

const Set& WeightedSBGraph::E() const { return _E; }

const PWMap& WeightedSBGraph::map1() const { return _map1; }

const PWMap& WeightedSBGraph::map2() const { return _map2; }

const PWMap& WeightedSBGraph::Emap() const { return _Emap; }

void WeightedSBGraph::set_V(const Set& V) { _V = V; }

void WeightedSBGraph::set_Vmap(const PWMap& Vmap) { _Vmap = Vmap; }

void WeightedSBGraph::set_E(const Set& E) { _E = E; }

void WeightedSBGraph::set_map1(const PWMap& map1)
{
  _map1 = map1;
  _E = _map1.domain().intersection(_map2.domain());
}

void WeightedSBGraph::set_map2(const PWMap& map2)
{
  _map2 = map2;
  _E = _map1.domain().intersection(_map2.domain());
}

void WeightedSBGraph::set_Emap(const PWMap& Emap) { _Emap = Emap; }

void WeightedSBGraph::set_node_weights(NodeWeight& node_weights) { _node_weights = std::move(node_weights); }

NodeWeight WeightedSBGraph::get_node_weights() const { return _node_weights; }

void WeightedSBGraph::set_node_weight(const Set& node_set, int weight) { _node_weights[node_set] = weight; }

int WeightedSBGraph::get_node_weight(const Set& node_set) const { return _node_weights.at(node_set); }

void WeightedSBGraph::set_edge_costs(EdgeCost& edge_costs) { _edge_costs = std::move(edge_costs); }

EdgeCost WeightedSBGraph::get_edge_costs() const { return _edge_costs; }

void WeightedSBGraph::set_edge_cost(const Set& edge_set, unsigned cost) { _edge_costs[edge_set] = cost; }

unsigned WeightedSBGraph::get_edge_cost(const Set& edge_set) const { return _edge_costs.at(edge_set); }

ostream& operator<<(ostream& os, const WeightedSBGraph& graph)
{
  os << "V: " << graph.V() << "\n";
  os << "Vmap: " << graph.Vmap() << "\n\n";
  os << "E: " << graph.E() << "\n";
  os << "map1: " << graph.map1() << "\n";
  os << "map2: " << graph.map2() << "\n";
  os << "Emap: " << graph.Emap() << "\n";

  os << "node weight = << ";
  for (const auto& [set, weight] : graph.get_node_weights()) {
    os << set << " ↦ " << weight << ", ";
  }

  os << "\b >>" << endl;

  os << "edge costs = << ";
  for (const auto& [set, weight] : graph.get_edge_costs()) {
    os << set << " ↦ " << weight << ", ";
  }

  os << "\b >>" << endl;

  return os;
}

}  // namespace LIB

}  // namespace SBG
