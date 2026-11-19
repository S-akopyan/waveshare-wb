import React from 'react'
import ReactDOM from 'react-dom/client'
import App from './App'
import { renderMediaRows } from './mediaRows'
import './index.css'
Object.assign(window, { renderMediaRows })
ReactDOM.createRoot(document.getElementById('root')!).render(<React.StrictMode><App/></React.StrictMode>)
