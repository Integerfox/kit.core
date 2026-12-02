# Kit::Dm
@brief namespace description for Kit::Dm
@namespace Kit::Dm @brief

The 'Dm' namespace is the root namespace for a framework of the Data Model
architecture pattern.

The Data Model software architecture pattern is a data-oriented pattern where
modules interact with each other via data instances (a.k.a. model points) with
no direct dependencies between modules.

The data model consists of all the model point instances in your design, and it
is the canonical authority for the data, which determines the application
behavior. Model points have the following features:

- The value stored in a model point can be of any type or any data
  structure. A model point's value should be strictly data and not an
  object. That is, model points do not contain business rules or enforce
  policies (except for things like value range checking).

- Model point instances are type safe. That is, all read and write
  operations are specific to the model point's value type.

- Model points have atomic operations for accessing their value or
  state. This means that accessing model point values is a thread-safe
  operation.

- Model points have a valid or invalid state independent of their value.

- Model points provide a subscription mechanism for clients to receive
  change notifications when a model point's value changes or if the  
  model point's validity changes.

## Observers and static construction

Observers are **not** bound to an event queue when they are constructed. An
observer's owner must bind it with `setEventQueue()` when the owner is started
or opened (i.e. in the event queue's thread), **before** the observer is
attached to a model point.

This is by design. An event queue (`Kit::EventQueue::IQueue`) inherits
`IChangeNotification` *virtually*, i.e. converting a reference to an event
queue (e.g. an `IQueue&` argument, or a `Kit::EventQueue::Server` object) to an
`IChangeNotification&` reads the event queue object - and fails, typically a
crash, when the event queue has not been constructed yet. Since the
construction order of statically allocated objects is unspecified across
translation units, the binding must NOT be done in a constructor - including
calling `setEventQueue()` from the owner's constructor.

```cpp
MyServer::MyServer( Kit::EventQueue::IQueue& myEventQueue )
    : Kit::Itc::OpenCloseSync( myEventQueue )   // Only binds the IQueue& (no conversion)
{
    m_observer.setCallback<MyServer, &MyServer::changed>( this );
}

void MyServer::request( OpenMsg& msg ) noexcept
{
    m_observer.setEventQueue( m_eventQueue );   // NOT in the constructor
    mp_foo.attach( m_observer );
    ...
}
```

See `Kit::Dm::ObserverBase` ("Binding to an event queue"). The same applies to
`Kit::System::Timer`, whose timing source (`Kit::System::ITimingSource`) is
also inherited virtually by an event queue: call `setTimingSource()` when the
owner is started, NOT in a constructor.
