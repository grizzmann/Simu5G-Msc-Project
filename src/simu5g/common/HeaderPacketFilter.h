// Copyright (C) 2026. Distributed under the license in the repository root.
#ifndef SIMU5G_HEADERPACKETFILTER_H
#define SIMU5G_HEADERPACKETFILTER_H

#include <memory>
#include <inet/common/packet/PacketFilter.h>

namespace simu5g {

// INET records every dissected chunk of a protocol, including Ethernet padding
// and FCS. multimap::find() need not select the first equivalent entry, so an
// unindexed "ethernetmac.dest" can address the FCS. Make an unindexed lookup
// mean index zero, as INET's explicitly indexed lookup already does. Keep all
// chunks and the rest of INET's expression and packet-name matching semantics.
class HeaderPacketFilter : public inet::PacketFilter
{
    class Resolver : public DynamicExpressionResolver
    {
        HeaderPacketFilter *owner_;

        omnetpp::cValue first(const char *name)
        {
            if (isupper(name[0])) {
                auto it = owner_->classNameToChunkMap.lower_bound(name);
                if (it != owner_->classNameToChunkMap.end() && it->first == name)
                    return const_cast<inet::Chunk *>(it->second.get());
                return omnetpp::cValue(omnetpp::any_ptr(owner_->findPacketTag(name)));
            }
            auto protocol = inet::Protocol::findProtocol(name);
            if (protocol != nullptr) {
                auto it = owner_->protocolToChunkMap.lower_bound(protocol);
                if (it != owner_->protocolToChunkMap.end() && it->first == protocol)
                    return const_cast<inet::Chunk *>(it->second.get());
                return omnetpp::cValue(omnetpp::any_ptr(nullptr));
            }
            return omnetpp::cValue();
        }

      public:
        explicit Resolver(HeaderPacketFilter *owner) : DynamicExpressionResolver(owner), owner_(owner) {}
        IResolver *dup() const override { return new Resolver(owner_); }

        omnetpp::cValue readVariable(omnetpp::cExpression::Context *context, const char *name) override
        {
            if (strcmp(name, "pk") != 0 && (isupper(name[0]) || inet::Protocol::findProtocol(name) != nullptr))
                return first(name);
            return DynamicExpressionResolver::readVariable(context, name);
        }

        omnetpp::cValue readMember(omnetpp::cExpression::Context *context, const omnetpp::cValue& object, const char *name) override
        {
            if (object.getType() == omnetpp::cValue::POINTER && dynamic_cast<inet::Packet *>(object.objectValue()) != nullptr
                    && (isupper(name[0]) || inet::Protocol::findProtocol(name) != nullptr))
                return first(name);
            return DynamicExpressionResolver::readMember(context, object, name);
        }
    };

  public:
    using inet::PacketFilter::setExpression;

    void setExpression(const char *expression)
    {
        delete filterExpression;
        filterExpression = nullptr;
        if (strcmp(expression, "true") != 0) {
            auto parsed = std::make_unique<omnetpp::cDynamicExpression>();
            parsed->parse(expression, new Resolver(this));
            filterExpression = parsed.release();
        }
    }
};

inline void configurePacketFilter(HeaderPacketFilter& filter, const char *spec)
{
    std::string expression = spec;
    if (expression.rfind("expr(", 0) == 0 && expression.back() == ')')
        filter.setExpression(expression.substr(5, expression.size() - 6).c_str());
    else
        filter.setPattern(spec);
}

} // namespace simu5g

#endif
